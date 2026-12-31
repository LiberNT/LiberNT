/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A join of displays when it is nested, interrupted, on another session's display or fails halfway
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#define EngDeviceIoControl DriverIoControl
#define EngpBuildDetachedModeList DriverBuildModeList
#define LDEVOBJ_bProbeAndCaptureDevmode DriverCaptureMode
#define PDEVOBJ_bAttachDisplay DriverAttach
#define PDEVOBJ_bDetachDisplay DriverDetach
#define PDEVOBJ_bSwitchMultiDisplayMode DriverSwitchModes
#include "subsystems/win/win32k/user/ntuser/display.c"
#undef EngDeviceIoControl
#undef EngpBuildDetachedModeList
#undef LDEVOBJ_bProbeAndCaptureDevmode
#undef PDEVOBJ_bAttachDisplay
#undef PDEVOBJ_bDetachDisplay
#undef PDEVOBJ_bSwitchMultiDisplayMode
#include <hostrt.h>
#define DISPLAY_COUNT 18
#include "win32k_displays.h"
#include <pthread.h>

C_ASSERT(DISPLAY_COUNT > MULTI_LAYOUT_MAX_DISPLAYS);

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;
ULONG gulRemoteSessionId = MAXULONG;
static PDEVOBJ Parked;
static ULONG ActiveConsole, StoredAttach[DISPLAY_COUNT], KeyDevice;
static BOOL Writable, FailMove, IoFailed, FailAfterSwitch, FailLate, OtherSession, FailQuery;
/* The sources that were off before a change; one of them is on afterwards only with its display on the desktop */
static BOOL WasOff[DISPLAY_COUNT];
static LONG StoredX[DISPLAY_COUNT];
static DWORD QueryError, QueryLength;
/* The driver lists the modes from before for a source without an output */
static BOOL KeepsModes;
/* The driver call that fails, counted from the start of a change; none without one */
static LONG FailCall = -1;
static ULONG Calls;
/* Every driver call after that one fails too */
static BOOL FailOnward;
/* Displays that cannot attach, or whose mode cannot be captured, and one whose monitor arrives when another source goes on */
static ULONG FailAttachMask, FailCaptureMask, Arriving, ArrivesWith;

ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 1; }
ULONG NTAPI RtlGetActiveConsoleId(VOID) { return ActiveConsole; }
VOID NTAPI RtlSetActiveConsoleId(ULONG SessionId) { ActiveConsole = SessionId; }
BOOLEAN NTAPI UserChangeConsoleInput(VOID) { return TRUE; }
VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID) { }
PGRAPHICS_DEVICE NTAPI EngpGetDisconnectedGraphicsDevice(VOID) { return NULL; }
BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return FALSE; }

/* What the driver does with a request for one of the sources in AnswerMask, the first time or each time */
typedef enum { Works, NoRequest, NoRequestInDxgkrnl, NoDispatch, NeverSent, FailsAfter, NoData, Outcomes } OUTCOME;
typedef enum { AskSource, SwitchOn, SwitchOff, Requests } REQUEST;

static const char *const OutcomeNames[Outcomes] =
{
    "works", "is not known to a miniport", "is not known to dxgkrnl", "is not known to a driver", "is not sent", "fails after it", "has no data"
};
static const DWORD OutcomeErrors[Outcomes] =
{
    ERROR_SUCCESS, ERROR_INVALID_FUNCTION, (DWORD)STATUS_NOT_SUPPORTED, (DWORD)STATUS_INVALID_DEVICE_REQUEST,
    ERROR_NOT_ENOUGH_MEMORY, (DWORD)STATUS_DELETE_PENDING, ERROR_SUCCESS
};
static OUTCOME Answer[Requests];
static BOOL AnswerOnce[Requests], Asked[DISPLAY_COUNT];
static ULONG AnswerMask;

static BOOL CallFails(VOID)
{
    const LONG Call = (LONG)Calls++;

    return FailCall >= 0 && (Call == FailCall || (FailOnward && Call > FailCall));
}

/* Memory that only the fakes need does not count */
#define WITHOUT_POOL_FAILURE(Statement) \
    do { LONG FailAfter = HostPoolFailAfter; HostPoolFailAfter = -1; Statement; HostPoolFailAfter = FailAfter; } while (0)

DWORD APIENTRY DriverIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    if (CallFails())
    {
        /* A request to switch a source holds when the driver fails after it; one that never arrived changes nothing */
        if (FailLate && Code == IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP)
            (VOID)EngDeviceIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
        else
            IoFailed = TRUE;
        *Returned = 0;
        return ERROR_GEN_FAILURE;
    }
    if (AnswerMask & (1u << IndexOfDevice((PGRAPHICS_DEVICE)Device)))
    {
        ULONG Index = IndexOfDevice((PGRAPHICS_DEVICE)Device);
        REQUEST Request = Code == IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP ? AskSource :
                          Code != IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP ? Requests : *(PULONG)In != 0 ? SwitchOn : SwitchOff;
        OUTCOME Outcome = Request != Requests ? Answer[Request] : Works;

        if (Request != Requests && AnswerOnce[Request])
            Answer[Request] = Works;
        Asked[Index] |= Request == AskSource && Outcome == Works;
        if (Outcome == FailsAfter)
            (VOID)EngDeviceIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
        if (Outcome != Works)
        {
            /* The buffer of a failed request holds the wrong answer */
            if (Request == AskSource)
                *(PULONG)Out = !SourceOn[Index];
            *Returned = 0;
            return OutcomeErrors[Outcome];
        }
    }
    /* A driver that does not know the request, or that answers without data */
    if (FailQuery && Code == IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP)
    {
        *(PULONG)Out = !SourceOn[(PGRAPHICS_DEVICE)Device - Devices];
        *Returned = QueryLength;
        return QueryError;
    }
    if (Code == IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP && *(PULONG)In != 0 && Arriving != 0 && Device == (HANDLE)&Devices[ArrivesWith])
    {
        Lost[Arriving] = FALSE;
        InterlockedExchange(&Devices[Arriving].lMonitorEvent, 1);
        Arriving = 0;
        UserQueueDisplayConfigurationUpdate();
    }
    if (FailAfterSwitch && Code == IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP)
    {
        (VOID)EngDeviceIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
        *Returned = 0;
        return ERROR_GEN_FAILURE;
    }
    return EngDeviceIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
}

BOOL NTAPI DriverBuildModeList(PGRAPHICS_DEVICE pGraphicsDevice, BOOL bRefresh)
{
    BOOL Result = EngpBuildDetachedModeList(pGraphicsDevice, bRefresh);

    if (KeepsModes)
    {
        pGraphicsDevice->cDevModes = ModeCounts[IndexOfDevice(pGraphicsDevice)];
        Result = TRUE;
    }
    if (!CallFails())
        return Result;
    pGraphicsDevice->cDevModes = 0;
    return FALSE;
}

BOOL DriverCaptureMode(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW Requested, PDEVMODEW *Selected, BOOL Closest)
{
    BOOL Result;

    if (CallFails() || (FailCaptureMask & (1u << IndexOfDevice(pGraphicsDevice))))
        return FALSE;
    WITHOUT_POOL_FAILURE(Result = LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, Requested, Selected, Closest));
    return Result;
}

BOOL NTAPI DriverAttach(PMDEVOBJ *ppmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm, PPDEVOBJ *pppdevDisplay)
{
    BOOL Result;

    if (CallFails() || (FailAttachMask & (1u << IndexOfDevice(pGraphicsDevice))))
        return FALSE;
    WITHOUT_POOL_FAILURE(Result = PDEVOBJ_bAttachDisplay(ppmdev, pGraphicsDevice, pdm, pppdevDisplay));
    return Result;
}

BOOL NTAPI DriverDetach(PMDEVOBJ *ppmdev, PPDEVOBJ ppdevDisplay, PPDEVOBJ *pppdevRemaining)
{
    BOOL Result;

    if (CallFails())
        return FALSE;
    WITHOUT_POOL_FAILURE(Result = PDEVOBJ_bDetachDisplay(ppmdev, ppdevDisplay, pppdevRemaining));
    return Result;
}

BOOL NTAPI DriverSwitchModes(PMDEVOBJ pmdev, ULONG cDisplays, PPDEVOBJ *appdev, PDEVMODEW *apdm)
{
    BOOL Result;

    if (CallFails())
        return FALSE;
    WITHOUT_POOL_FAILURE(Result = PDEVOBJ_bSwitchMultiDisplayMode(pmdev, cDisplays, appdev, apdm));
    return Result;
}

BOOL NTAPI PDEVOBJ_bMoveToDisplay(PPDEVOBJ ppdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    HOST_CHECK(ppdev == &GlobalPdev && gpmdev->cDev == 1 && gppdevDetached == NULL);
    HOST_CHECK(pGraphicsDevice->DeviceObject == NULL || SourceOn[IndexOfDevice(pGraphicsDevice)]);
    if (FailMove)
        return FALSE;
    Parked.pGraphicsDevice = ppdev->pGraphicsDevice;
    Parked.pGraphicsDevice->StateFlags &= ~(DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE);
    gppdevDetached = &Parked;
    ppdev->pGraphicsDevice = pGraphicsDevice;
    pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    SetMode(ppdev, pdm);
    return TRUE;
}

BOOL NTAPI LDEVOBJ_bCaptureScaledMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *pdm, PDEVMODEW *ppdmScaled)
{
    *ppdmScaled = NULL;
    if (CallFails() || pGraphicsDevice->cDevModes == 0)
        return FALSE;
    WITHOUT_POOL_FAILURE(*ppdmScaled = CopyMode(pdm));
    (*ppdmScaled)->dmFields |= DM_POSITION;
    return TRUE;
}

VOID NTAPI PDEVOBJ_vReleaseDetachedDisplay(VOID) { gppdevDetached = NULL; }

/* The displays have no saved settings; a change can be stored for each of them */
NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key)
{
    if (!Writable)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Key = (HKEY)&Writable;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RegQueryValue(HKEY Key, PCWSTR Name, ULONG Type, PVOID Data, PULONG Size)
{
    WCHAR DeviceKey[2] = L"A";
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT && wcscmp(Name, Devices[i].szNtDeviceName) != 0; i++);
    if (i == DISPLAY_COUNT)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    DeviceKey[0] = (WCHAR)(L'A' + i);
    RtlCopyMemory(Data, DeviceKey, sizeof(DeviceKey));
    return STATUS_SUCCESS;
}

BOOL NTAPI RegReadDWORD(HKEY Key, PCWSTR Name, PDWORD Value) { return FALSE; }

VOID NTAPI RegWriteDWORD(HKEY Key, PCWSTR Name, DWORD Value)
{
    if (wcscmp(Name, L"Attach.ToDesktop") == 0)
        StoredAttach[KeyDevice] = Value;
    if (wcscmp(Name, L"Attach.RelativeX") == 0)
        StoredX[KeyDevice] = (LONG)Value;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    KeyDevice = Attributes->ObjectName->Buffer[0] - L'A';
    HOST_CHECK(KeyDevice < DISPLAY_COUNT);
    *Key = &Writable;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { return STATUS_SUCCESS; }

BOOL NTAPI MDEVOBJ_bNewDisplayMode(PMDEVOBJ pmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ULONG i;

    pdm->dmPosition.x = pdm->dmPosition.y = 0;
    for (i = 0; i < pmdev->cDev; i++)
        pdm->dmPosition.x += (LONG)pmdev->dev[i].ppdev->pdmwDev->dmPelsWidth;
    pdm->dmFields |= DM_POSITION;
    return TRUE;
}

NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR Name, PLUID Luid, PULONG Source)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT && wcscmp(Name, Devices[i].szNtDeviceName) != 0; i++);
    Luid->LowPart = 1;
    Luid->HighPart = 0;
    *Source = i;
    return STATUS_SUCCESS;
}

static VOID ForgetLayouts(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        if (gapDisplayLayouts[i] != NULL)
            ExFreePoolWithTag(gapDisplayLayouts[i], USERTAG_DISPLAYINFO);
        gapDisplayLayouts[i] = NULL;
    }
    giNextDisplayLayout = 0;
}

/* The first OnDesktop of the Present displays show the desktop; the outputs of the others are off, their monitors connected */
static VOID Start(ULONG Present, ULONG OnDesktop)
{
    ULONG i;

    ForgetLayouts();
    StartDesktop(OnDesktop);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Unarranged[i] = i != 0 && i < Present;
        if (i >= Present)
            Devices[i].szWinDeviceName[0] = 0;
        SourceOn[i] = i < OnDesktop;
        Devices[i].bSourceOff = !SourceOn[i];
        WasOff[i] = !SourceOn[i];
        StoredAttach[i] = MAXULONG;
    }
    gppdevDetached = NULL;
    gbConsoleSession = TRUE;
    gulRemoteSessionId = MAXULONG;
    ActiveConsole = 1;
    gUserDisplayConfigurationPending = gUserDisplayDetachPending = 0;
    Unlocked = NULL;
    FailMove = IoFailed = Writable = FailAfterSwitch = FailLate = OtherSession = FailQuery = FALSE;
    FailCall = -1;
    FailOnward = FALSE;
    Calls = FailAttachMask = FailCaptureMask = Arriving = AnswerMask = 0;
}

static VOID CheckState(const char *Case)
{
    ULONG i;

    HOST_CHECK_MSG(gpDisplayJoinThread == NULL, "%s: a join is still open", Case);
    HOST_CHECK_MSG(gDisplayBatch == DisplayBatchNone, "%s: a batch is still open", Case);
    HOST_CHECK_MSG(gpmdev->cDev >= 1, "%s: no display is left", Case);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        HOST_CHECK_MSG(!Devices[i].bSourceOnToJoin, "%s: source %u still waits for the end of its join", Case, i);
        HOST_CHECK_MSG(IoFailed || DesktopDisplay(i) == NULL || SourceOn[i], "%s: display %u is on the desktop and its source is off", Case, i);
        HOST_CHECK_MSG(IoFailed || !WasOff[i] || DesktopDisplay(i) != NULL || !SourceOn[i], "%s: source %u was off and is on without its display",
                       Case, i);
        HOST_CHECK_MSG(IoFailed || (OtherSession && !SourceOn[i]) || SourceOn[i] == !Devices[i].bSourceOff, "%s: source %u is %s, win32k says otherwise", Case, i, SourceOn[i] ? "on" : "off");
    }
}

static VOID CheckEnd(const char *Case)
{
    CheckState(Case);
    CheckNothingHeld();
}

static VOID FinishUpdates(const char *Case)
{
    ULONG Updates;

    for (Updates = 0; (gUserDisplayConfigurationPending != 0 || gUserDisplayDetachPending != 0) && Updates < 20; Updates++)
        co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(Updates < 20, "%s: updates go on without end", Case);
}

/* What a join does to one source, one event and the next update */
static VOID TestJoinState(VOID)
{
    Start(2, 1);
    UserBeginDisplayJoin(CDS_TEST);
    HOST_CHECK(gpDisplayJoinThread == NULL);

    UserBeginDisplayJoin(0);
    HOST_CHECK(UserSetDisplayOnDesktop(&Devices[1], TRUE));
    HOST_CHECK(Devices[1].bSourceOnToJoin && !Devices[1].bSourceOff && SourceOn[1]);
    HOST_CHECK(UserSetDisplayOnDesktop(&Devices[1], FALSE));
    HOST_CHECK(!Devices[1].bSourceOnToJoin && Devices[1].bSourceOff && !SourceOn[1]);
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == DISPLAY_UPDATE_JOIN, "an event of the join is pending as %d",
                   (int)gUserDisplayConfigurationPending);
    /* A change inside the change neither ends the join nor forgets its events */
    UserBeginDisplayJoin(0);
    gUserDisplayConfigurationPending = 0;
    UserEndDisplayJoin();
    HOST_CHECK(gpDisplayJoinThread == NULL);
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == DISPLAY_UPDATE_EVENT, "after the join: %d is pending",
                   (int)gUserDisplayConfigurationPending);
    UserEndDisplayJoin();

    /* A join without an event asks for nothing */
    gUserDisplayConfigurationPending = 0;
    UserBeginDisplayJoin(0);
    UserEndDisplayJoin();
    HOST_CHECK(gUserDisplayConfigurationPending == 0);

    /* The display did not join, and its own event does not make it try again */
    UserBeginDisplayJoin(0);
    HOST_CHECK(UserListJoiningModes(&Devices[1]) && SourceOn[1]);
    Devices[1].lMonitorEvent = 1;
    UserQueueDisplayConfigurationUpdate();
    UserEndDisplayJoin();
    HOST_CHECK(gUserDisplayConfigurationPending == DISPLAY_UPDATE_JOIN && Devices[1].lMonitorEvent == 0 && !SourceOn[1]);
    gUserDisplayConfigurationPending = 0;

    /* A display without a device has no source to switch */
    Devices[1].DeviceObject = NULL;
    UserBeginDisplayJoin(0);
    HOST_CHECK(!UserListJoiningModes(&Devices[1]) && !SourceOn[1] && Devices[1].bSourceOff && !Devices[1].bSourceOnToJoin);
    UserEndDisplayJoin();
    CheckEnd("one source");
}

/* One display joins while an event tells of another one: the next update lets that one join too */
static VOID TestEventForAnother(VOID)
{
    Start(3, 1);
    Lost[2] = TRUE;
    AnnounceSwitches = TRUE;
    AnnouncedDevice = 2;
    UserQueueDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK(gpmdev->cDev == 2 && DesktopDisplay(1) != NULL);
    Lost[2] = FALSE;
    FinishUpdates("an event for another display");
    HOST_CHECK_MSG(gpmdev->cDev == 3, "an event for another display: %u displays", gpmdev->cDev);
    CheckEnd("an event for another display");
}

/* A display that cannot join keeps no other display off, and leaves no gap between those that joined */
static VOID TestOthersJoin(VOID)
{
    ULONG Failing, Kind, Update, i, Expected;
    LONG Result, x;

    for (Failing = 0; Failing < 8; Failing += 2)
    {
        for (Kind = 0; Kind < 4; Kind++)
        {
            Start(3, 1);
            Writable = Kind == 3;
            if (Kind == 1)
                FailCaptureMask = Failing;
            else
                FailAttachMask = Failing;
            AnnounceSwitches = TRUE;
            AnnouncedDevice = 0;
            for (Update = 0; Update < 2; Update++)
            {
                if (Kind < 2)
                {
                    UserQueueDisplayConfigurationUpdate();
                    co_UserProcessDisplayConfigurationUpdate();
                }
                else
                {
                    Result = UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, Kind == 3);
                    HOST_CHECK_MSG((Result == ERROR_SUCCESS) == (Failing == 0), "failing %u, kind %u: result %d", Failing, Kind, (int)Result);
                }
                if (Kind == 2 && Failing == 2)
                    HOST_CHECK(DesktopDisplay(2) != NULL && DesktopDisplay(2)->pdmwDev->dmPosition.x == 1360);
                if (Kind == 3 && Update == 0)
                    HOST_CHECK_MSG(StoredX[1] == 1360 && StoredX[2] == 2720, "stored at %d and %d", (int)StoredX[1], (int)StoredX[2]);
                FinishUpdates("a display that cannot join");
                for (i = 0, x = 0; i < 3; i++)
                {
                    Expected = !(Failing & (1u << i));
                    HOST_CHECK_MSG((DesktopDisplay(i) != NULL) == (BOOL)Expected, "failing %u, kind %u: display %u is %s", Failing, Kind, i,
                                   Expected ? "off" : "on");
                    if (DesktopDisplay(i) == NULL)
                        continue;
                    HOST_CHECK_MSG(DesktopDisplay(i)->pdmwDev->dmPosition.x == x, "failing %u, kind %u: display %u is at %d", Failing, Kind, i,
                                   (int)DesktopDisplay(i)->pdmwDev->dmPosition.x);
                    x += (LONG)DesktopDisplay(i)->pdmwDev->dmPelsWidth;
                    HOST_CHECK(Kind != 3 || StoredAttach[i] != 0);
                }
                CheckEnd("a display that cannot join");
            }
        }
    }
}

/* A display that fails to take over the desktop leaves the one that has it */
static VOID TestNoHandOver(VOID)
{
    Start(3, 1);
    FailAttachMask = 2;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) != ERROR_SUCCESS);
    FinishUpdates("no hand over");
    HOST_CHECK(DesktopDisplay(0) != NULL && DesktopDisplay(1) == NULL);
    CheckEnd("no hand over");
    Start(3, 3);
    Lost[1] = TRUE;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    HOST_CHECK(gpmdev->cDev == 1 && DesktopDisplay(0) != NULL);
    CheckEnd("the others leave");
}

/* The first display is to leave and the second to take its place, but another one cannot join: nobody shares a place */
static VOID TestJoinFailsBeforeLeave(VOID)
{
    DISPLAYCONFIG_PATH_INFO Paths[3];
    ULONG Failing, Kind, i, j;
    RECTL Rect[4];

    for (Kind = 0; Kind < 2; Kind++)
    {
        for (Failing = 1; Failing < 4; Failing++)
        {
            Start(4, 2);
            FailAttachMask = Failing << 2;
            RtlZeroMemory(Paths, sizeof(Paths));
            for (i = 0; i < 3; i++)
            {
                Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
                Paths[i].sourceInfo.adapterId.LowPart = 1;
                Paths[i].sourceInfo.id = i + 1;
                Paths[i].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
            }
            HOST_CHECK((Kind == 0 ? UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) :
                        UserSetSuppliedDisplayConfig(3, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY)) != ERROR_SUCCESS);
            FinishUpdates("a join that fails before the first display leaves");
            HOST_CHECK_MSG(DesktopDisplay(0) != NULL && DesktopDisplay(1) != NULL, "kind %u, failing %u: a display left", Kind, Failing);
            for (i = 0; i < gpmdev->cDev; i++)
            {
                MultiDisplayRect(gpmdev->dev[i].ppdev, &Rect[i]);
                for (j = 0; j < i; j++)
                    HOST_CHECK_MSG(Rect[i].left >= Rect[j].right || Rect[j].left >= Rect[i].right, "kind %u, failing %u: two displays share a place", Kind, Failing);
            }
            HOST_CHECK(MultiLayoutValid(Rect, gpmdev->cDev));
            CheckEnd("a join that fails before the first display leaves");
        }
    }
}

/* A monitor that comes while another display fails to join is announced by that join, and still joins */
static VOID TestMonitorArrives(VOID)
{
    ULONG Round;

    for (Round = 0; Round < 3; Round++)
    {
        Start(3, 1);
        FailAttachMask = Round < 2 ? 4 : 0;
        Lost[1] = TRUE;
        /* The updates before saw another monitor there */
        Devices[1].bMonitorSeen = Round == 0;
        Arriving = 1;
        ArrivesWith = 2;
        if (Round != 1)
        {
            UserQueueDisplayConfigurationUpdate();
            co_UserProcessDisplayConfigurationUpdate();
        }
        else
        {
            (VOID)UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE);
        }
        HOST_CHECK(Arriving == 0);
        FinishUpdates("a monitor that arrives");
        HOST_CHECK_MSG(DesktopDisplay(1) != NULL, "round %u: the monitor that arrived stays dark", Round);
        HOST_CHECK((DesktopDisplay(2) != NULL) == (Round == 2));
        CheckEnd("a monitor that arrives");
    }
}

/* The join tried a display without a monitor, and its monitor comes while the join goes on */
static VOID TestMonitorArrivesAfterTry(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;
    LONG Result;

    Start(3, 1);
    Lost[1] = TRUE;
    Devices[1].bMonitorSeen = FALSE;
    FailCaptureMask = 2;
    FailAttachMask = 4;
    UserBeginDisplayJoin(0);
    Mode = *GlobalPdev.pdmwDev;
    Mode.dmPosition.x = (LONG)Mode.dmPelsWidth;
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    HOST_CHECK(UserChangeDisplayTopology(&Name, &Mode, 0, &Result) && Result == DISP_CHANGE_BADMODE);
    HOST_CHECK(Devices[1].bSourceOnToJoin && SourceOn[1]);
    Arriving = 1;
    ArrivesWith = 2;
    RtlInitUnicodeString(&Name, Devices[2].szWinDeviceName);
    HOST_CHECK(UserChangeDisplayTopology(&Name, &Mode, 0, &Result) && Result != DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Arriving == 0);
    FailCaptureMask = 0;
    UserEndDisplayJoin();
    HOST_CHECK(!SourceOn[1] && !SourceOn[2]);
    FinishUpdates("a monitor that arrives after the try of its display");
    HOST_CHECK_MSG(DesktopDisplay(1) != NULL, "the monitor that arrived after the try of its display stays dark");
    CheckEnd("a monitor that arrives after the try of its display");

    /* A monitor that went after the try of its display is new when it comes back during the next join */
    Start(3, 1);
    FailAttachMask = 6;
    UserBeginDisplayJoin(0);
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    HOST_CHECK(UserChangeDisplayTopology(&Name, &Mode, 0, &Result) && Result != DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Devices[1].bMonitorSeen);
    Lost[1] = TRUE;
    UserEndDisplayJoin();
    FailAttachMask = 4;
    Arriving = 1;
    ArrivesWith = 2;
    UserBeginDisplayJoin(0);
    RtlInitUnicodeString(&Name, Devices[2].szWinDeviceName);
    HOST_CHECK(UserChangeDisplayTopology(&Name, &Mode, 0, &Result) && Result != DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(Arriving == 0);
    UserEndDisplayJoin();
    FinishUpdates("a monitor that comes back during the next join");
    HOST_CHECK_MSG(DesktopDisplay(1) != NULL, "the monitor that came back during the next join stays dark");
    CheckEnd("a monitor that comes back during the next join");
}

/* The driver announces what a failing join switches on a display that lost its monitor: that does not start the updates over */
static VOID TestUpdatesEnd(VOID)
{
    ULONG Announced;

    for (Announced = 1; Announced < 3; Announced++)
    {
        Start(3, 1);
        Lost[Announced] = TRUE;
        FailAttachMask = 6;
        AnnounceSwitches = TRUE;
        AnnouncedDevice = Announced;
        InterlockedExchange(&Devices[Announced].lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates("a display that fails beside a lost monitor");
        HOST_CHECK(gpmdev->cDev == 1);
        CheckEnd("a display that fails beside a lost monitor");

        /* A new event of that display is tried again */
        Lost[Announced] = FALSE;
        FailAttachMask = 0;
        InterlockedExchange(&Devices[Announced].lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates("both can join");
        HOST_CHECK(gpmdev->cDev == 3);
        CheckEnd("both can join");
    }
}

/* Another session switched the source off, which only the driver knows */
static VOID TestSourceOffBefore(VOID)
{
    ULONG i;

    Start(2, 1);
    Devices[1].bSourceOff = FALSE;
    FailAttachMask = 2;
    UserQueueDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(!SourceOn[1], "the source that another session switched off stays on");
    CheckEnd("a source that was off before");

    /* The first question or each one is not answered: the source stays as it was, whatever this session remembers */
    for (i = 0; i < 8; i++)
    {
        Start(2, 1);
        SourceOn[1] = i & 1;
        Devices[1].bSourceOff = i & 1;
        FailAttachMask = 2;
        AnswerMask = 2;
        RtlZeroMemory(Answer, sizeof(Answer));
        Answer[AskSource] = i & 2 ? NoData : NeverSent;
        AnswerOnce[AskSource] = (i & 4) == 0;
        UserQueueDisplayConfigurationUpdate();
        co_UserProcessDisplayConfigurationUpdate();
        HOST_CHECK_MSG(DesktopDisplay(1) == NULL && SourceOn[1] == (BOOL)(i & 1), "question %u without an answer: the source that was %s is %s", i,
                       i & 1 ? "on" : "off", SourceOn[1] ? "on" : "off");
    }

    /* A driver that switched the source and then failed does not tell */
    Start(2, 1);
    FailAttachMask = 2;
    FailAfterSwitch = TRUE;
    UserQueueDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(!SourceOn[1], "the source that went on in spite of an error stays on");
    CheckEnd("a source that went on in spite of an error");

    /* Both at once */
    Start(2, 1);
    Devices[1].bSourceOff = FALSE;
    FailAttachMask = 2;
    FailAfterSwitch = TRUE;
    UserQueueDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(!SourceOn[1], "the source that another session switched off stays on after an error");
    CheckEnd("a source that was off before and went on in spite of an error");

    /* One that was on stays on, whatever this session remembers */
    Start(2, 1);
    SourceOn[1] = TRUE;
    Devices[1].bSourceOff = TRUE;
    FailAttachMask = 2;
    FailAfterSwitch = TRUE;
    UserQueueDisplayConfigurationUpdate();
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(SourceOn[1], "the source that was on before the error went off");

    /* Without an answer from the driver, what this session remembers counts */
    for (i = 0; i < 4; i++)
    {
        Start(2, 1);
        SourceOn[1] = i & 1;
        Devices[1].bSourceOff = !SourceOn[1];
        WasOff[1] = !SourceOn[1];
        FailAttachMask = 2;
        FailQuery = TRUE;
        QueryError = i & 2 ? ERROR_SUCCESS : ERROR_INVALID_FUNCTION;
        QueryLength = i & 2 ? 0 : sizeof(ULONG);
        UserQueueDisplayConfigurationUpdate();
        co_UserProcessDisplayConfigurationUpdate();
        HOST_CHECK_MSG(SourceOn[1] == (BOOL)(i & 1), "without an answer %u the source that was %s is %s", i, i & 1 ? "on" : "off",
                       SourceOn[1] ? "on" : "off");
    }
}

/* Three displays one below the other, of which the middle one cannot join; and a trial of a mode that does not exist */
static VOID TestColumn(VOID)
{
    DISPLAYCONFIG_PATH_INFO Paths[3];
    DISPLAYCONFIG_MODE_INFO Mode[3];
    ULONG i;

    RtlZeroMemory(Paths, sizeof(Paths));
    RtlZeroMemory(Mode, sizeof(Mode));
    for (i = 0; i < 3; i++)
    {
        Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
        Paths[i].sourceInfo.adapterId.LowPart = 1;
        Paths[i].sourceInfo.id = i;
        Paths[i].sourceInfo.modeInfoIdx = i;
        Mode[i].infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        Mode[i].sourceMode.width = 1360;
        Mode[i].sourceMode.height = 765;
        Mode[i].sourceMode.position.y = (LONG)i * 765;
        Mode[i].sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
    }
    Start(3, 1);
    FailAttachMask = 2;
    HOST_CHECK(UserSetSuppliedDisplayConfig(3, Paths, 3, Mode, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_GEN_FAILURE);
    HOST_CHECK(gpmdev->cDev == 2 && DesktopDisplay(2) != NULL);
    if (DesktopDisplay(2) != NULL)
        HOST_CHECK_MSG(DesktopDisplay(2)->pdmwDev->dmPosition.x == 0 && DesktopDisplay(2)->pdmwDev->dmPosition.y == 765, "the last one is at %d,%d",
                       (int)DesktopDisplay(2)->pdmwDev->dmPosition.x, (int)DesktopDisplay(2)->pdmwDev->dmPosition.y);
    CheckEnd("a column");

    Start(3, 1);
    SourceOn[1] = SourceOn[2] = TRUE;
    WasOff[1] = WasOff[2] = FALSE;
    Devices[1].bSourceOff = Devices[2].bSourceOff = FALSE;
    Mode[1].sourceMode.width = 999;
    HOST_CHECK(UserSetSuppliedDisplayConfig(3, Paths, 3, Mode, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VALIDATE) == ERROR_BAD_CONFIGURATION);
    HOST_CHECK(gpmdev->cDev == 1);
    CheckEnd("a trial of a column");
}

typedef struct _PLACE_CASE
{
    const char *Name;
    ULONG Count;
    struct { BOOL bAttach, bNew, bPlace; LONG x, y, NewX, NewY; } Display[3];
} PLACE_CASE;

static const PLACE_CASE Places[] =
{
    { "two new displays at one place", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, TRUE, TRUE, 1360, 0, 1360, 0 }, { TRUE, TRUE, TRUE, 1360, 0, 2720, 0 } } },
    { "a new display at the place of a later one", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, TRUE, TRUE, 1360, 0, 2720, 0 }, { TRUE, FALSE, TRUE, 1360, 0, 1360, 0 } } },
    { "a new display with a place of its own", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, TRUE, TRUE, -1360, 0, -1360, 0 }, { TRUE, FALSE, TRUE, 1360, 0, 1360, 0 } } },
    { "the same column", 2, { { TRUE, FALSE, TRUE, 1360, 0, 1360, 0 }, { TRUE, TRUE, TRUE, 1360, 765, 1360, 765 } } },
    { "the same row", 2, { { TRUE, FALSE, TRUE, 0, 765, 0, 765 }, { TRUE, TRUE, TRUE, 1360, 765, 1360, 765 } } },
    { "one place below the main display", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, FALSE, TRUE, 0, 765, 0, 765 }, { TRUE, TRUE, TRUE, 0, 765, 1360, 0 } } },
    { "a duplicate of the main display", 2, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, TRUE, TRUE, 0, 0, 0, 0 } } },
    { "a new display listed before the main one", 3, { { TRUE, TRUE, TRUE, 1360, 0, 2720, 0 }, { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, FALSE, TRUE, 1360, 0, 1360, 0 } } },
    { "displays that were arranged", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, FALSE, TRUE, 1360, 0, 1360, 0 }, { TRUE, FALSE, TRUE, 1360, 0, 1360, 0 } } },
    { "the place of one that leaves", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { FALSE, FALSE, TRUE, 2720, 0, 2720, 0 }, { TRUE, TRUE, TRUE, 2720, 0, 2720, 0 } } },
    { "one without a place", 3, { { TRUE, FALSE, TRUE, 0, 0, 0, 0 }, { TRUE, FALSE, FALSE, 2720, 0, 2720, 0 }, { TRUE, TRUE, TRUE, 2720, 0, 2720, 0 } } },
};

static VOID TestPlaces(VOID)
{
    STORED_DISPLAY Stored[3];
    ULONG Case, i;

    for (Case = 0; Case < RTL_NUMBER_OF(Places); Case++)
    {
        RtlZeroMemory(Stored, sizeof(Stored));
        for (i = 0; i < Places[Case].Count; i++)
        {
            Stored[i].pGraphicsDevice = &Devices[i];
            Stored[i].bAttach = Places[Case].Display[i].bAttach;
            Stored[i].bNew = Places[Case].Display[i].bNew;
            Stored[i].dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | (Places[Case].Display[i].bPlace ? DM_POSITION : 0);
            Stored[i].dm.dmPelsWidth = 1360;
            Stored[i].dm.dmPelsHeight = 765;
            Stored[i].dm.dmPosition.x = Places[Case].Display[i].x;
            Stored[i].dm.dmPosition.y = Places[Case].Display[i].y;
        }
        UserSeparateNewDisplays(Stored, Places[Case].Count);
        for (i = 0; i < Places[Case].Count; i++)
        {
            HOST_CHECK_MSG(Stored[i].dm.dmPosition.x == Places[Case].Display[i].NewX && Stored[i].dm.dmPosition.y == Places[Case].Display[i].NewY,
                           "%s: display %u is at %d,%d", Places[Case].Name, i, (int)Stored[i].dm.dmPosition.x, (int)Stored[i].dm.dmPosition.y);
            HOST_CHECK(!!(Stored[i].dm.dmFields & DM_POSITION) == Places[Case].Display[i].bPlace);
        }
    }
}

/* A display that grows into its neighbour moves it */
static VOID TestGrowingDisplay(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    Start(2, 2);
    Mode = Modes[0][2];
    HOST_CHECK(Mode.dmPelsWidth == 1920);
    RtlInitUnicodeString(&Name, Devices[0].szWinDeviceName);
    HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(gpmdev->cDev == 2 && DesktopDisplay(0)->pdmwDev->dmPelsWidth == 1920);
    HOST_CHECK_MSG(DesktopDisplay(1)->pdmwDev->dmPosition.x == 1920, "the neighbour is at %d", (int)DesktopDisplay(1)->pdmwDev->dmPosition.x);
    CheckEnd("a display that grows");
}

/* The external displays share the desktop, whatever was on before. Winlogon gets one, which gives the console away afterwards */
static VOID TestExternalDisplays(VOID)
{
    ULONG Before, Display, Logon;
    LONG Result, x;

    for (Logon = 0; Logon < 2; Logon++)
    {
        for (Before = 1; Before <= 3; Before++)
        {
            Start(3, Before);
            Writable = TRUE;
            LogonProcess = Logon != 0;
            ListsWhileOff = TRUE;
            Result = UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, FALSE, FALSE);
            HOST_CHECK_MSG(Result == ERROR_SUCCESS, "logon %u, %u on before: a trial returns %d", Logon, Before, (int)Result);
            HOST_CHECK_MSG(gpmdev->cDev == Before, "trying it changed %u displays to %u", Before, gpmdev->cDev);
            HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, !Logon) == ERROR_SUCCESS);
            FinishUpdates("the external displays");
            HOST_CHECK(DesktopDisplay(0) == NULL && (Logon || StoredAttach[0] == 0));
            HOST_CHECK_MSG(gpmdev->cDev == (Logon ? 1 : 2), "logon %u, %u on before: %u displays", Logon, Before, gpmdev->cDev);
            HOST_CHECK(gpmdev->ppdevGlobal->pGraphicsDevice == &Devices[1] || gpmdev->cDev > 1);
            for (Display = 1, x = 0; Display < 3; Display++)
            {
                if (Logon && Display == 2)
                    break;
                HOST_CHECK_MSG(DesktopDisplay(Display) != NULL, "%u on before: display %u is off", Before, Display);
                if (DesktopDisplay(Display) == NULL)
                    continue;
                HOST_CHECK_MSG(DesktopDisplay(Display)->pdmwDev->dmPosition.x == x, "display %u is at %d", Display,
                               (int)DesktopDisplay(Display)->pdmwDev->dmPosition.x);
                x += (LONG)DesktopDisplay(Display)->pdmwDev->dmPelsWidth;
                HOST_CHECK(Logon || StoredAttach[Display] == 1);
            }
            LogonProcess = ListsWhileOff = FALSE;
            CheckEnd("the external displays");
        }
    }
}

/* The displays of Order are side by side on the desktop, the first one is main, and the other ones of three are off */
static VOID StartOrder(const UCHAR *Order, ULONG Count)
{
    PPDEVOBJ Remaining;
    ULONG i, On = 0;
    LONG x = 0;

    Start(3, 3);
    for (i = 0; i < Count; i++)
    {
        On |= 1u << Order[i];
        Pdevs[Order[i]].pdmwDev->dmPosition.x = x;
        x += (LONG)Pdevs[Order[i]].pdmwDev->dmPelsWidth;
    }
    for (i = 0; i < 3; i++)
    {
        if (On & (1u << i))
            continue;
        HOST_CHECK(PDEVOBJ_bDetachDisplay(&gpmdev, &Pdevs[i], &Remaining));
        SourceOn[i] = FALSE;
        Devices[i].bSourceOff = WasOff[i] = TRUE;
    }
    EngpSetPrimaryGraphicsDevice(&Devices[Order[0]]);
}

/* When every later call fails too, nothing can put the displays right until the next change or event */
static ULONG CheckLayout(const char *Case, BOOL Broken)
{
    ULONG i, j, On = 0, Main = 0, Origin = 0;
    RECTL Rect[3];

    for (i = 0; i < 3; i++)
    {
        On |= (ULONG)(DesktopDisplay(i) != NULL) << i;
        Main |= (ULONG)((Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0) << i;
    }
    for (i = 0; i < gpmdev->cDev; i++)
    {
        MultiDisplayRect(gpmdev->dev[i].ppdev, &Rect[i]);
        if (Rect[i].left == 0 && Rect[i].top == 0)
            Origin |= 1u << IndexOfDevice(gpmdev->dev[i].ppdev->pGraphicsDevice);
        for (j = 0; j < i; j++)
            HOST_CHECK_MSG(Broken || Rect[i].left >= Rect[j].right || Rect[j].left >= Rect[i].right, "%s: two displays share a place", Case);
    }
    HOST_CHECK_MSG(Broken || gpmdev->cDev == 1 || MultiLayoutValid(Rect, gpmdev->cDev), "%s: the displays have a gap", Case);
    HOST_CHECK_MSG(Main != 0 && (Main & (Main - 1)) == 0 && (Broken || Main == Origin), "%s: main %#x, at the origin %#x", Case, Main, Origin);
    return On;
}

static LONG ChooseExternal(ULONG Kind)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    ULONG i;

    if (Kind < 2)
        return UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, Kind == 1);
    RtlZeroMemory(Paths, sizeof(Paths));
    for (i = 0; i < 2; i++)
    {
        Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
        Paths[i].sourceInfo.adapterId.LowPart = 1;
        Paths[i].sourceInfo.id = i + 1;
        Paths[i].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    }
    return UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY);
}

/* The external displays are chosen from every order of one, two or three displays, and every step of it fails: an allocation, a
 * driver call before or after its effect, that call and all later ones, or whatever some of the displays need. */
static VOID TestExternalFailures(VOID)
{
    static const UCHAR Orders[][4] =
    {
        { 1, 0 }, { 1, 1 }, { 1, 2 }, { 2, 0, 1 }, { 2, 1, 0 }, { 2, 0, 2 }, { 2, 2, 0 }, { 2, 1, 2 }, { 2, 2, 1 },
        { 3, 0, 1, 2 }, { 3, 0, 2, 1 }, { 3, 1, 0, 2 }, { 3, 1, 2, 0 }, { 3, 2, 0, 1 }, { 3, 2, 1, 0 }
    };
    static const char *const FailNames[] = { "allocation", "call", "late call", "calls from", "late calls from", "attaching of", "modes of" };
    ULONG Order, Kind, Pass, Before, Failed, On, Live, SavedAttach[3], i, Total = 0;
    LONG SavedX[3];
    BOOL Reached;
    char Case[120];
    LONG Fail, Result;

    for (Order = 0; Order < RTL_NUMBER_OF(Orders); Order++)
    {
        for (Kind = 0; Kind < 3; Kind++)
        {
            for (Pass = 0; Pass < RTL_NUMBER_OF(FailNames); Pass++)
            {
                for (Fail = 0, Reached = TRUE; Reached && Fail < 200; Fail++)
                {
                    StartOrder(&Orders[Order][1], Orders[Order][0]);
                    snprintf(Case, sizeof(Case), "external kind %u from order %u, %s %d fails", Kind, Order, FailNames[Pass], (int)Fail);
                    Before = CheckLayout(Case, FALSE);
                    Writable = TRUE;
                    for (i = 0; i < 3; i++)
                    {
                        SavedAttach[i] = StoredAttach[i] = (Before >> i) & 1;
                        SavedX[i] = StoredX[i] = DesktopDisplay(i) != NULL ? (LONG)DesktopDisplay(i)->pdmwDev->dmPosition.x : -1;
                    }
                    Live = HostPoolAllocations - HostPoolFrees;
                    if (Pass == 0)
                        HostPoolFailAfter = Fail;
                    else if (Pass < 5)
                        FailCall = Fail;
                    else if (Pass == 5)
                        FailAttachMask = (ULONG)Fail;
                    else
                        FailCaptureMask = (ULONG)Fail;
                    FailLate = Pass == 2 || Pass == 4;
                    FailOnward = Pass == 3 || Pass == 4;
                    Result = ChooseExternal(Kind);
                    Reached = Pass == 0 ? HostPoolFailAfter < 0 : Pass < 5 ? (LONG)Calls > Fail : Fail < 7;
                    HostPoolFailAfter = FailCall = -1;
                    FailOnward = FALSE;
                    Failed = CheckLayout(Case, Pass == 3 || Pass == 4);
                    CheckEnd(Case);
                    if (Result == ERROR_SUCCESS)
                        HOST_CHECK_MSG(Failed == 6 || (Kind < 2 && Pass != 5 && Failed != 0 && (Failed & 1) == 0), "%s: it succeeds with displays %#x", Case, Failed);
                    else
                        HOST_CHECK_MSG((Before & ~Failed) == 0, "%s: error %d, displays %#x became %#x", Case, (int)Result, Before, Failed);
                    for (i = 0; i < 3; i++)
                    {
                        if (Result != ERROR_SUCCESS || Kind != 1)
                            HOST_CHECK_MSG(StoredAttach[i] == SavedAttach[i] && StoredX[i] == SavedX[i], "%s: display %u is saved", Case, i);
                        else if (DesktopDisplay(i) != NULL)
                            HOST_CHECK_MSG(StoredAttach[i] == 1 && StoredX[i] == DesktopDisplay(i)->pdmwDev->dmPosition.x,
                                           "%s: display %u is saved at %d", Case, i, (int)StoredX[i]);
                        else if (i == 0)
                            HOST_CHECK_MSG(StoredAttach[i] == 0, "%s: the first display is not saved as off", Case);
                    }
                    IoFailed = IoFailed && Result != ERROR_SUCCESS;
                    if (Pass == 3 || Pass == 4)
                    {
                        InterlockedExchange(&Devices[0].lMonitorEvent, 1);
                        UserQueueDisplayConfigurationUpdate();
                    }
                    FinishUpdates(Case);
                    On = CheckLayout(Case, FALSE);
                    HOST_CHECK_MSG(Pass == 3 || Pass == 4 || (Failed & ~On) == 0, "%s: displays %#x became %#x afterwards", Case, Failed, On);
                    CheckEnd(Case);
                    /* The same choice works once nothing fails */
                    FailAttachMask = FailCaptureMask = 0;
                    IoFailed = FALSE;
                    Result = ChooseExternal(Kind);
                    FinishUpdates(Case);
                    On = CheckLayout(Case, FALSE);
                    HOST_CHECK_MSG(Result == ERROR_SUCCESS && On == 6, "%s: chosen again: error %d, displays %#x", Case, (int)Result, On);
                    CheckEnd(Case);
                    ForgetLayouts();
                    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Live, "%s: %d allocations are left", Case,
                                   (int)(HostPoolAllocations - HostPoolFrees - Live));
                    Total++;
                }
                HOST_CHECK(Fail < 200);
            }
        }
    }
    printf("%u failures of the external displays\n", Total);
}

/* More displays than a layout holds: the change takes as many as fit, on or off */
static VOID TestManyDisplays(VOID)
{
    static const UINT32 Topologies[] = { SDC_TOPOLOGY_INTERNAL, SDC_TOPOLOGY_EXTERNAL, SDC_TOPOLOGY_EXTEND };
    static const ULONG On[] = { 1, MULTI_LAYOUT_MAX_DISPLAYS - 1, MULTI_LAYOUT_MAX_DISPLAYS };
    ULONG Case, i, Off;

    for (Case = 0; Case < RTL_NUMBER_OF(Topologies); Case++)
    {
        Start(DISPLAY_COUNT, 1);
        Writable = TRUE;
        HOST_CHECK(UserSetDisplayTopology(Topologies[Case], TRUE, TRUE) == ERROR_SUCCESS);
        HOST_CHECK_MSG(gpmdev->cDev == On[Case], "%u displays", gpmdev->cDev);
        for (i = Off = 0; i < DISPLAY_COUNT; i++)
            Off += StoredAttach[i] == 0;
        HOST_CHECK_MSG(Off == MULTI_LAYOUT_MAX_DISPLAYS - On[Case], "%u displays are stored as off", Off);
        CheckEnd("many displays");
    }
}

/* A display that belongs to no device, or to the boot driver of the main one, is not stored as off */
static VOID TestNotExternal(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 2; Case++)
    {
        Start(3, 1);
        Writable = TRUE;
        if (Case == 0)
            Devices[2].DeviceObject = NULL;
        else
            Devices[0].pVgaDevice = &Devices[2];
        HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, TRUE) == ERROR_SUCCESS);
        HOST_CHECK(StoredAttach[1] == 0);
        HOST_CHECK_MSG(StoredAttach[2] == MAXULONG, "case %u: the third is stored as %u", Case, StoredAttach[2]);
        Devices[0].pVgaDevice = NULL;
        CheckEnd("not external");
    }
}


/* An update before there is a desktop only refreshes the displays */
static VOID TestNoDesktop(VOID)
{
    Start(2, 1);
    gpmdev = NULL;
    gUserDisplayConfigurationPending = DISPLAY_UPDATE_EVENT;
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK(gUserDisplayConfigurationPending == 0 && gpDisplayJoinThread == NULL);
    gpmdev = &Desktop.Mdev;
}

static ULONG Unlocks;

static VOID CheckWhileUnlocked(VOID)
{
    Unlocks++;
    CheckState("while the lock is free");
}

/* The desktop of a session without the console is on a display that has no device */
static VOID StartWithoutConsole(VOID)
{
    Start(2, 1);
    Devices[0].DeviceObject = NULL;
    gbConsoleSession = FALSE;
    ActiveConsole = 7;
    Unlocks = 0;
    Unlocked = CheckWhileUnlocked;
}

/* The session takes a display whose output is off, with the console or without it */
static VOID TestOtherSession(BOOL Console)
{
    ULONG Case;
    LONG Expected, Result;

    for (Case = 0; Case < 4; Case++)
    {
        StartWithoutConsole();
        if (Case == 1)
            FailMove = TRUE;
        else if (Case == 2)
            Lost[1] = TRUE;
        else if (Case == 3)
            Devices[1].szWinDeviceName[0] = 0;
        Expected = Case == 0 ? ERROR_SUCCESS : Console && Case != 1 ? ERROR_BUSY : ERROR_GEN_FAILURE;
        Result = Console ? UserAttachConsole() : UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE);
        HOST_CHECK_MSG(Result == Expected, "console %d, case %u: result %d", Console, Case, (int)Result);
        HOST_CHECK_MSG(SourceOn[1] == (Case == 0) && Devices[1].bSourceOff == (Case != 0), "console %d, case %u: the source is %s", Console, Case, SourceOn[1] ? "on" : "off");
        HOST_CHECK(gpmdev->cDev == 1 && GlobalPdev.pGraphicsDevice == &Devices[Case == 0]);
        HOST_CHECK(Unlocks == (Case == 0 ? 1 : 0) || (Case == 0 && Unlocks > 0));
        HOST_CHECK(gbConsoleSession == (Console && Case == 0));
        HOST_CHECK_MSG(ActiveConsole == (Console && Case == 0 ? 1 : 7), "console %d, case %u: session %u has the console", Console, Case, ActiveConsole);
        SourceOn[0] = TRUE;
        CheckEnd("another session");
    }
}

typedef enum
{
    MonitorsReturn, Extend, Duplicate, OnlyFirst, OnlySecond, Supplied, ByName, Stored, MonitorGoes, DeviceGoes, ConsoleGoes, Changes
} CHANGE;

static const char *const ChangeNames[Changes] =
{
    "the monitors return", "extend", "duplicate", "only the first", "only the second", "supplied paths", "a display by name",
    "the stored settings", "a monitor goes", "a device goes", "the console goes"
};

static LONG Change(CHANGE Kind)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    UNICODE_STRING Name;
    DEVMODEW Mode;
    ULONG i;

    switch (Kind)
    {
        case MonitorsReturn:
            Lost[1] = Lost[2] = FALSE;
            UserQueueDisplayConfigurationUpdate();
            co_UserProcessDisplayConfigurationUpdate();
            return ERROR_SUCCESS;
        case MonitorGoes:
            Lost[2] = TRUE;
            UserQueueDisplayConfigurationUpdate();
            co_UserProcessDisplayConfigurationUpdate();
            return ERROR_SUCCESS;
        case DeviceGoes:
            if (gpmdev->cDev < 2 && DesktopDisplay(2) != NULL)
                return ERROR_SUCCESS;
            Removed[2] = TRUE;
            UserQueueDisplayConfigurationUpdate();
            co_UserProcessDisplayConfigurationUpdate();
            return ERROR_SUCCESS;
        case ConsoleGoes:
            /* A session whose desktop spans several displays keeps the console */
            return UserAttachConsole();
        case Extend:
            return UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE);
        case Duplicate:
            return UserSetDisplayTopology(SDC_TOPOLOGY_CLONE, TRUE, FALSE);
        case OnlyFirst:
            return UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE);
        case OnlySecond:
            return UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE);
        case Supplied:
            RtlZeroMemory(Paths, sizeof(Paths));
            for (i = 0; i < 2; i++)
            {
                Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
                Paths[i].sourceInfo.adapterId.LowPart = 1;
                Paths[i].sourceInfo.id = i;
                Paths[i].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
            }
            return UserSetSuppliedDisplayConfig(2, Paths, 0, NULL, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY);
        case ByName:
            Mode = Modes[1][0];
            Mode.dmFields |= DM_POSITION;
            Mode.dmPosition.x = 1360;
            RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
            return IntChangeDisplaySettings(&Name, &Mode, 0, FALSE);
        default:
            return UserChangeDisplaySettings(NULL, NULL, 0, NULL);
    }
}

static VOID StartChange(ULONG OnDesktop, BOOL bOtherSession)
{
    ULONG i;

    Start(3, OnDesktop);
    OtherSession = bOtherSession;
    for (i = OnDesktop; OtherSession && i < 3; i++)
        Devices[i].bSourceOff = FALSE;
    if (OnDesktop == 1)
        Lost[1] = Lost[2] = FALSE;
}

/* Every memory allocation and every driver call of each change fails once, a call before and after its effect, and also when
 * another session switched the sources off */
static VOID TestFailures(VOID)
{
    ULONG Kind, OnDesktop, Pass, Live, Total = 0;
    LONG Fail;
    BOOL Reached;
    char Case[120];

    for (Kind = 0; Kind < Changes; Kind++)
    {
        for (OnDesktop = 1; OnDesktop <= 3; OnDesktop++)
        {
            for (Pass = 0; Pass < 6; Pass++)
            {
                for (Fail = -1, Reached = TRUE; Reached && Fail < 200; Fail++)
                {
                    StartChange(OnDesktop, Pass >= 3);
                    FailLate = Pass % 3 == 2;
                    snprintf(Case, sizeof(Case), "%s from %u displays%s, %s %d fails%s", ChangeNames[Kind], OnDesktop,
                             OtherSession ? " after another session" : "", Pass % 3 ? "call" : "allocation", (int)Fail, FailLate ? " late" : "");
                    Live = HostPoolAllocations - HostPoolFrees;
                    if (Pass % 3)
                        FailCall = Fail;
                    else
                        HostPoolFailAfter = Fail;
                    (VOID)Change((CHANGE)Kind);
                    Reached = Fail < 0 || (Pass % 3 ? (LONG)Calls > Fail : HostPoolFailAfter < 0);
                    HostPoolFailAfter = FailCall = -1;
                    CheckEnd(Case);
                    FinishUpdates(Case);
                    CheckEnd(Case);
                    ForgetLayouts();
                    HOST_CHECK_MSG(Fail < 0 || HostPoolAllocations - HostPoolFrees == Live, "%s: %d allocations are left", Case,
                                   (int)(HostPoolAllocations - HostPoolFrees - Live));
                    /* The next change works again */
                    IoFailed = FALSE;
                    if (Kind != MonitorGoes && Kind != DeviceGoes)
                    {
                        HOST_CHECK_MSG(Change(Extend) == ERROR_SUCCESS, "%s: extend does not work after it", Case);
                        FinishUpdates(Case);
                        HOST_CHECK_MSG(gpmdev->cDev == 3, "%s: %u displays after extend", Case, gpmdev->cDev);
                        CheckEnd(Case);
                    }
                    Total++;
                }
                HOST_CHECK(Fail < 200);
            }
        }
    }
    printf("%u failures injected\n", Total);
}

/* The driver switches a source on or off, or not, and says so, or not. What must hold after each change:
 * a display on the desktop has its source on; a source that was on stays on; one that the join turned on goes off again, or
 * is remembered for the next join; and a source counts as off only when the driver said so */
static VOID CheckSources(const char *Case, const BOOL *Before, const BOOL *Wrong, ULONG Failing)
{
    ULONG i;

    HOST_CHECK_MSG(gpDisplayJoinThread == NULL && gDisplayBatch == DisplayBatchNone, "%s: a join is still open", Case);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK_MSG(!Devices[i].bSourceOnToJoin, "%s: source %u still waits for the end of its join", Case, i);
        if (DesktopDisplay(i) != NULL)
        {
            HOST_CHECK_MSG(SourceOn[i], "%s: display %u is on the desktop and its source is off", Case, i);
            HOST_CHECK_MSG(!Devices[i].bSourceLeftOn, "%s: the source of display %u is to go off", Case, i);
        }
        else if (Before[i])
        {
            HOST_CHECK_MSG(SourceOn[i] || (Failing & (1u << i)) == 0, "%s: source %u was on and is off", Case, i);
        }
        else
        {
            HOST_CHECK_MSG(!SourceOn[i] || Devices[i].bSourceLeftOn, "%s: source %u was off and stays on", Case, i);
        }
        HOST_CHECK_MSG(!Devices[i].bSourceOff || !SourceOn[i] || (Wrong[i] && !Asked[i]), "%s: source %u is on and counts as off", Case, i);
    }
}

static const CHANGE JoinKinds[] = { MonitorsReturn, Extend, Duplicate, OnlySecond, Supplied, ByName, Stored };

static VOID TestSourceOutcomes(VOID)
{
    BOOL Before[DISPLAY_COUNT], Wrong[DISPLAY_COUNT];
    ULONG Query, On, Off, Once, State, Mask, Attach, Kind, Second, i, Total = 0;
    LONG Result;
    char Case[240];

    for (Query = 0; Query < Outcomes; Query++)
    for (On = 0; On < NoData; On++)
    for (Off = 0; Off < NoData; Off++)
    for (Once = 0; Once < 8; Once++)
    for (State = 0; State < 4; State++)
    for (Mask = 2; Mask <= 6; Mask += 4)
    for (Attach = 0; Attach < 2; Attach++)
    for (Kind = 0; Kind < RTL_NUMBER_OF(JoinKinds); Kind++)
    for (Second = 0; Second < 2; Second++)
    {
        BOOL NoQuery = Query >= NoRequest && Query <= NoDispatch, NoSwitch = On >= NoRequest && On <= NoDispatch;

        /* A failure that happens once is another case only where there is one, and a driver knows a request or it does not */
        if (((Once & 1) && Query == Works) || ((Once & 2) && On == Works) || ((Once & 4) && Off == Works) ||
            ((Once & 1) && NoQuery) || ((Once & 2) && NoSwitch) || (Once & 4 && Off >= NoRequest && Off <= NoDispatch))
            continue;
        if (NoSwitch != (Off >= NoRequest && Off <= NoDispatch) || (NoSwitch && (On != Off || Query != On || !(State & 1))))
            continue;
        /* What the session remembers is all there is about a driver that cannot be asked */
        if (NoQuery && !NoSwitch && (State == 1 || State == 2))
            continue;
        Start(3, 1);
        snprintf(Case, sizeof(Case), "asking %s%s, on %s%s, off %s%s, the source is %s and counts as %s, displays %u, %s, %s, then %s",
                 OutcomeNames[Query], Once & 1 ? " once" : "", OutcomeNames[On], Once & 2 ? " once" : "", OutcomeNames[Off],
                 Once & 4 ? " once" : "", State & 1 ? "on" : "off", State & 2 ? "on" : "off", Mask, Attach ? "cannot join" : "can join",
                 ChangeNames[JoinKinds[Kind]], Second ? "the same" : "all works");
        RtlZeroMemory(Wrong, sizeof(Wrong));
        RtlZeroMemory(Asked, sizeof(Asked));
        for (i = 1; i < 3; i++)
        {
            if (!(Mask & (1u << i)))
                continue;
            SourceOn[i] = State & 1;
            Devices[i].bSourceOff = !(State & 2);
            Wrong[i] = (State & 1) != (State >> 1);
        }
        RtlCopyMemory(Before, SourceOn, sizeof(Before));
        Answer[AskSource] = (OUTCOME)Query;
        Answer[SwitchOn] = (OUTCOME)On;
        Answer[SwitchOff] = (OUTCOME)Off;
        for (i = 0; i < Requests; i++)
            AnswerOnce[i] = (Once >> i) & 1;
        AnswerMask = Mask;
        FailAttachMask = Attach ? Mask : 0;
        Result = Change(JoinKinds[Kind]);
        CheckSources(Case, Before, Wrong, FailAttachMask);
        FinishUpdates(Case);
        CheckSources(Case, Before, Wrong, FailAttachMask);
        if (Once == 0)
        {
            /* The stored settings name no other display. Else one joins when its source is known to have gone on, and when it was known before how to put that back */
            BOOL Joins = !Attach && JoinKinds[Kind] != Stored && (Query == Works || NoQuery) &&
                         (On == Works || NoSwitch || (Query == Works && (On == FailsAfter || (State & 1))));

            HOST_CHECK_MSG((DesktopDisplay(1) != NULL) == Joins, "%s: the display %s", Case, Joins ? "does not join" : "joins");
            HOST_CHECK_MSG(JoinKinds[Kind] != ByName || (Result == DISP_CHANGE_SUCCESSFUL) == Joins, "%s: result %d", Case, (int)Result);
            HOST_CHECK_MSG(JoinKinds[Kind] != ByName || Joins || Attach || Result == DISP_CHANGE_FAILED || (On != Works && !NoSwitch), "%s: result %d", Case, (int)Result);
        }
        if (Second)
        {
            (VOID)Change(JoinKinds[Kind]);
            FinishUpdates(Case);
            CheckSources(Case, Before, Wrong, FailAttachMask);
        }
        /* The driver works again: what it left on goes off with the next join, also when that one fails */
        if (!NoSwitch)
            RtlZeroMemory(Answer, sizeof(Answer));
        (VOID)Change(OnlyFirst);
        for (i = 1; i < 3; i++)
            Before[i] = DesktopDisplay(i) != NULL || (SourceOn[i] && !Devices[i].bSourceLeftOn);
        FailAttachMask = 6;
        (VOID)Change(Extend);
        FinishUpdates(Case);
        CheckSources(Case, Before, Wrong, FailAttachMask);
        for (i = 1; i < 3; i++)
            HOST_CHECK_MSG(!Devices[i].bSourceLeftOn, "%s: source %u stays on after a join with a driver that works", Case, i);
        /* A display that failed for a passing reason joins */
        FailAttachMask = 0;
        HOST_CHECK_MSG(Change(Extend) == ERROR_SUCCESS && gpmdev->cDev == 3, "%s: %u displays after extend", Case, gpmdev->cDev);
        FinishUpdates(Case);
        CheckSources(Case, Before, Wrong, 0);
        (VOID)Change(OnlyFirst);
        FinishUpdates(Case);
        for (i = 1; i < 3; i++)
            HOST_CHECK_MSG(DesktopDisplay(i) == NULL && SourceOn[i] == (NoSwitch && (Mask & (1u << i))) && Devices[i].bSourceOff == !SourceOn[i], "%s: source %u stays on after its display left", Case, i);
        CheckNothingHeld();
        Total++;
    }
    printf("%u outcomes of the source requests\n", Total);
}

/* A source that did not go off is tried again when a join ends, by the session that has the console */
static VOID TestSourceLeftOn(VOID)
{
    ULONG Case;

    /* A source goes off without a question */
    Start(3, 2);
    RtlZeroMemory(Answer, sizeof(Answer));
    RtlZeroMemory(AnswerOnce, sizeof(AnswerOnce));
    AnswerMask = 2;
    Answer[AskSource] = NeverSent;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    FinishUpdates("a source that cannot be asked about");
    HOST_CHECK(DesktopDisplay(1) == NULL && !SourceOn[1] && Devices[1].bSourceOff);
    CheckEnd("a source that cannot be asked about");
    UserBeginDisplayJoin(0);
    HOST_CHECK(!UserListJoiningModes(&Devices[1]) && !SourceOn[1]);
    Answer[AskSource] = Works;
    HOST_CHECK(UserListJoiningModes(&Devices[1]) && SourceOn[1]);
    UserEndDisplayJoin();
    gUserDisplayConfigurationPending = 0;
    CheckEnd("a source that cannot be asked about once");

    for (Case = 0; Case < 4; Case++)
    {
        Start(3, 2);
        RtlZeroMemory(Answer, sizeof(Answer));
        RtlZeroMemory(AnswerOnce, sizeof(AnswerOnce));
        AnswerMask = 2;
        Answer[SwitchOff] = NeverSent;
        HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
        FinishUpdates("a source that does not go off");
        HOST_CHECK(DesktopDisplay(1) == NULL && SourceOn[1]);
        HOST_CHECK(Devices[1].bSourceLeftOn && !Devices[1].bSourceOff);

        Answer[SwitchOff] = Case == 3 ? NeverSent : Works;
        AnnounceSwitches = TRUE;
        AnnouncedDevice = 1;
        InterlockedExchange(&Devices[1].lMonitorEvent, Case == 1 ? 1 : 0);
        gbConsoleSession = Case != 2;
        UserBeginDisplayJoin(0);
        UserEndDisplayJoin();
        HOST_CHECK_MSG(SourceOn[1] == (Case >= 2), "case %u: the source is %s", Case, SourceOn[1] ? "on" : "off");
        HOST_CHECK_MSG(Devices[1].bSourceLeftOn == (Case == 3), "case %u: the source is %sto go off", Case, Devices[1].bSourceLeftOn ? "" : "not ");
        HOST_CHECK_MSG(Devices[1].lMonitorEvent == (Case == 1), "case %u: the event is %d", Case, (int)Devices[1].lMonitorEvent);
        gbConsoleSession = TRUE;
        gUserDisplayConfigurationPending = 0;
        CheckNothingHeld();
    }
}

/* The only display goes. Another one takes the desktop only when its source is known, and does so with the next update */
static VOID TestSourceForDesktop(VOID)
{
    ULONG Query, On, State, Fail, Once, i;
    BOOL Known, Moves;
    char Case[160];

    for (Query = 0; Query < Outcomes; Query++)
    for (On = 0; On < NoData; On++)
    for (State = 0; State < 2; State++)
    for (Fail = 0; Fail < 2; Fail++)
    for (Once = 0; Once < 2; Once++)
    {
        if ((Query >= NoRequest && Query <= NoDispatch) || (On >= NoRequest && On <= NoDispatch))
            continue;
        Start(2, 1);
        snprintf(Case, sizeof(Case), "the only display goes, asking %s, on %s, the source is %s, the move %s%s", OutcomeNames[Query], OutcomeNames[On],
                 State ? "on" : "off", Fail ? "fails" : "works", Once ? ", once" : "");
        SourceOn[1] = State;
        Devices[1].bSourceOff = State;
        Removed[0] = TRUE;
        RtlZeroMemory(Answer, sizeof(Answer));
        AnswerOnce[AskSource] = AnswerOnce[SwitchOn] = AnswerOnce[SwitchOff] = Once;
        Answer[AskSource] = (OUTCOME)Query;
        Answer[SwitchOn] = (OUTCOME)On;
        AnswerMask = 2;
        FailMove = Fail;
        Known = Query == Works || Once;
        Moves = Known && !Fail && (On != NeverSent || State || (Once && Query == Works));
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates(Case);
        /* After a try that fails, the display can still join and stay when the one without a device leaves */
        HOST_CHECK_MSG((GlobalPdev.pGraphicsDevice == &Devices[1]) == Moves || ((Fail || Once) && Known), "%s: the desktop %s", Case, Moves ? "stays" : "moves");
        HOST_CHECK_MSG(DesktopDisplay(1) == NULL || Known, "%s: the display joins", Case);
        HOST_CHECK_MSG(SourceOn[1] == (DesktopDisplay(1) != NULL || State), "%s: the source is %s, %u displays", Case, SourceOn[1] ? "on" : "off", gpmdev->cDev);
        HOST_CHECK(!Devices[1].bSourceOnToJoin && !Devices[1].bSourceLeftOn);
        FailMove = FALSE;
        for (i = 0; i < Requests; i++)
            Answer[i] = Works;
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates(Case);
        HOST_CHECK_MSG(GlobalPdev.pGraphicsDevice == &Devices[1] && SourceOn[1] && !Devices[1].bSourceOff, "%s: the desktop does not move later", Case);
        CheckNothingHeld();
    }
}

/* The desktop goes to a display without a monitor whose source was off: a monitor that comes later shows it */
static VOID TestDesktopWithoutMonitor(VOID)
{
    ULONG Console, Announce, On, Fails;
    char Case[120];

    for (Console = 0; Console < 2; Console++)
    for (Announce = 0; Announce < 2; Announce++)
    for (On = 0; On < NoData; On++)
    for (Fails = 0; Fails < 2; Fails++)
    {
        BOOL Moves = !Fails && On != NeverSent;

        if (On >= NoRequest && On <= NoDispatch)
            continue;
        Start(2, 1);
        snprintf(Case, sizeof(Case), "a display without a monitor%s%s, on %s, the move %s", Console ? ", the console" : "",
                 Announce ? ", announced" : "", OutcomeNames[On], Fails ? "fails" : "works");
        Lost[1] = KeepsModes = TRUE;
        AnnounceSwitches = Announce;
        AnnouncedDevice = 1;
        FailMove = Fails;
        RtlZeroMemory(Answer, sizeof(Answer));
        RtlZeroMemory(AnswerOnce, sizeof(AnswerOnce));
        Answer[SwitchOn] = (OUTCOME)On;
        AnswerMask = 2;
        if (Console)
        {
            gbConsoleSession = FALSE;
            HOST_CHECK_MSG((UserAttachConsole() == ERROR_SUCCESS) == Moves, "%s", Case);
        }
        else
        {
            Removed[0] = TRUE;
            UserQueueDisplayConfigurationUpdate();
            FinishUpdates(Case);
        }
        HOST_CHECK_MSG((GlobalPdev.pGraphicsDevice == &Devices[1]) == Moves, "%s: the desktop %s", Case, Moves ? "stays" : "moves");
        HOST_CHECK_MSG(SourceOn[1] == Moves, "%s: the source is %s", Case, SourceOn[1] ? "on" : "off");
        HOST_CHECK(!Devices[1].bSourceOnToJoin && !Devices[1].bSourceLeftOn);
        Lost[1] = AnnounceSwitches = FALSE;
        InterlockedExchange(&Devices[1].lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates(Case);
        HOST_CHECK_MSG(!Moves || (DesktopDisplay(1) != NULL && SourceOn[1]), "%s: the monitor that comes shows nothing", Case);
        CheckNothingHeld();
        KeepsModes = FALSE;
    }
}

static ULONG Other, UnlockAt;

static void *OtherThread(void *Context)
{
    (VOID)Change((CHANGE)Other);
    HOST_CHECK(gpDisplayJoinThread == NULL);
    return NULL;
}

static VOID ChangeOnOtherThread(VOID)
{
    pthread_t Thread;
    int Created, Joined;

    if (Unlocks++ != UnlockAt)
        return;
    CheckState("before the other change");
    Created = pthread_create(&Thread, NULL, OtherThread, NULL);
    Joined = Created == 0 ? pthread_join(Thread, NULL) : 0;
    HOST_CHECK(Created == 0 && Joined == 0);
    CheckState("after the other change");
}

/* Each change gives the user lock up, and another thread runs each other change there, at every such place */
static VOID TestInterleavings(VOID)
{
    ULONG First, OnDesktop, Announce, Total = 0;
    BOOL Reached;
    char Case[120];

    for (First = 0; First < Changes; First++)
    {
        for (Other = 0; Other < Changes; Other++)
        {
            for (OnDesktop = 1; OnDesktop <= 3; OnDesktop++)
            {
                for (Announce = 0; Announce < 2; Announce++)
                {
                    for (UnlockAt = 0, Reached = TRUE; Reached && UnlockAt < 50; UnlockAt++)
                    {
                        StartChange(OnDesktop, FALSE);
                        AnnounceSwitches = Announce;
                        AnnouncedDevice = 1;
                        snprintf(Case, sizeof(Case), "%s, then %s at unlock %u, from %u displays", ChangeNames[First], ChangeNames[Other], UnlockAt, OnDesktop);
                        Unlocks = 0;
                        Unlocked = ChangeOnOtherThread;
                        (VOID)Change((CHANGE)First);
                        Reached = Unlocks > UnlockAt;
                        Unlocked = NULL;
                        CheckEnd(Case);
                        FinishUpdates(Case);
                        CheckEnd(Case);
                        Total += Reached;
                    }
                    HOST_CHECK(UnlockAt < 50);
                }
            }
        }
    }
    printf("%u interleavings\n", Total);
}

static ULONG LeavingMeanwhile, LeavingAt;
static BOOL ShrinksMeanwhile;

/* A program takes a display off the desktop, or gives it another size */
static VOID TakeOffMeanwhile(VOID)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    if (Unlocks++ != LeavingAt)
        return;
    Unlocked = NULL;
    RtlInitUnicodeString(&Name, Devices[LeavingMeanwhile].szWinDeviceName);
    if (ShrinksMeanwhile)
    {
        Mode = Modes[LeavingMeanwhile][ModeCounts[LeavingMeanwhile] - 1];
        Mode.dmFields &= ~DM_POSITION;
        HOST_CHECK(Mode.dmPelsWidth != DesktopDisplay(LeavingMeanwhile)->pdmwDev->dmPelsWidth);
        HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
        return;
    }
    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    HOST_CHECK(IntChangeDisplaySettings(&Name, &Mode, 0, FALSE) == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(DesktopDisplay(LeavingMeanwhile) == NULL && gpmdev->cDev >= 2);
}

/* A monitor goes, and before the others close the gap, a program takes one of them off, which stays off, or changes its size */
static VOID TestLeavesMeanwhile(VOID)
{
    ULONG Fails, Gone, i, Total = 0;
    char Case[120];
    BOOL Reached;
    LONG cx;

    for (Gone = 0; Gone < 3; Gone++)
    for (LeavingMeanwhile = Gone + 1; LeavingMeanwhile < 4; LeavingMeanwhile++)
    for (ShrinksMeanwhile = 0; ShrinksMeanwhile < 2; ShrinksMeanwhile++)
    for (Fails = 0; Fails < 2; Fails++)
    for (LeavingAt = 0, Reached = TRUE; Reached && LeavingAt < 20; LeavingAt++)
    {
        Start(4, 4);
        snprintf(Case, sizeof(Case), "monitor %u goes and display %u %s at unlock %u%s", Gone, LeavingMeanwhile,
                 ShrinksMeanwhile ? "shrinks" : "leaves", LeavingAt, Fails ? ", attaching fails" : "");
        Unlocks = 0;
        Lost[Gone] = TRUE;
        FailAttachMask = Fails ? 1u << LeavingMeanwhile : 0;
        Unlocked = TakeOffMeanwhile;
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates(Case);
        Reached = Unlocked == NULL;
        Unlocked = NULL;
        Total += Reached;
        HOST_CHECK_MSG(!Reached || ShrinksMeanwhile || (DesktopDisplay(LeavingMeanwhile) == NULL && !SourceOn[LeavingMeanwhile]),
                       "%s: it is back, or its source is on", Case);
        HOST_CHECK_MSG(DesktopDisplay(Gone) == NULL && gpmdev->cDev == (Reached && !ShrinksMeanwhile ? 2u : 3u), "%s: %u displays", Case, gpmdev->cDev);
        for (i = 0, cx = 0; i < 4; i++)
        {
            if (DesktopDisplay(i) == NULL)
                continue;
            /* A program that takes one off when the others are in place leaves its gap */
            HOST_CHECK_MSG(DesktopDisplay(i)->pdmwDev->dmPosition.x == cx || (LeavingAt != 0 && !ShrinksMeanwhile), "%s: display %u is at %d, not at %d", Case, i,
                           (int)DesktopDisplay(i)->pdmwDev->dmPosition.x, (int)cx);
            cx += (LONG)DesktopDisplay(i)->pdmwDev->dmPelsWidth;
        }
        CheckEnd(Case);
    }
    HOST_CHECK(Total >= 24);
    printf("%u changes meanwhile\n", Total);
    FailAttachMask = 0;
}

static ULONG Seed;

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

/* Monitors come and go, displays fail to attach and programs change the topology, in the order that the seed gives */
static VOID TestRandomSteps(ULONG FirstSeed, ULONG Steps)
{
    ULONG Step, i, Kind;
    char Case[120];

    Seed = FirstSeed;
    Start(3, 1);
    AnnounceSwitches = TRUE;
    for (Step = 0; Step < Steps; Step++)
    {
        AnnouncedDevice = Random(3);
        FailAttachMask = Random(3) == 0 ? Random(8) : 0;
        FailCaptureMask = Random(8) == 0 ? Random(8) : 0;
        FailSwitch = Random(16) == 0;
        i = Random(3);
        /* One monitor stays: without any, the desktop has nowhere to go */
        if (Random(2) && (Lost[i] || !Lost[(i + 1) % 3] || !Lost[(i + 2) % 3]))
        {
            Lost[i] = !Lost[i];
            InterlockedExchange(&Devices[i].lMonitorEvent, 1);
            UserQueueDisplayConfigurationUpdate();
        }
        Kind = Random(8);
        snprintf(Case, sizeof(Case), "seed %u, step %u, kind %u", FirstSeed, Step, Kind);
        if (Kind == 0)
            co_UserProcessDisplayConfigurationUpdate();
        else if (Kind != 7)
            (VOID)Change((CHANGE)Kind);
        CheckEnd(Case);
        FinishUpdates(Case);
        CheckEnd(Case);
        if (Random(4) != 0)
            continue;
        /* Without failures every connected display joins again */
        FailAttachMask = FailCaptureMask = 0;
        FailSwitch = FALSE;
        InterlockedExchange(&Devices[0].lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
        FinishUpdates(Case);
        /* A desktop whose only display lost its monitor stays there, and no mode can be set beside it */
        for (i = 0; i < 3 && (DesktopDisplay(i) == NULL || !Lost[i]); i++);
        if (i < 3)
            continue;
        if (Lost[0] + Lost[1] + Lost[2] < 2)
            HOST_CHECK_MSG(UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE) == ERROR_SUCCESS, "%s: extend fails", Case);
        FinishUpdates(Case);
        for (i = 0; i < 3; i++)
            HOST_CHECK_MSG(Lost[i] || DesktopDisplay(i) != NULL, "%s: display %u is dark", Case, i);
        CheckEnd(Case);
    }
}

int main(void)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
        AddMode(i, 1920, 765);
    }
    TestJoinState();
    TestEventForAnother();
    TestOthersJoin();
    TestNoHandOver();
    TestJoinFailsBeforeLeave();
    TestMonitorArrives();
    TestMonitorArrivesAfterTry();
    TestUpdatesEnd();
    TestSourceOffBefore();
    TestColumn();
    TestPlaces();
    TestGrowingDisplay();
    TestManyDisplays();
    TestExternalDisplays();
    TestExternalFailures();
    TestNotExternal();
    TestNoDesktop();
    TestOtherSession(FALSE);
    TestOtherSession(TRUE);
    TestFailures();
    TestSourceOutcomes();
    TestSourceLeftOn();
    TestSourceForDesktop();
    TestDesktopWithoutMonitor();
    TestInterleavings();
    TestLeavesMeanwhile();
    for (i = 1; i <= 200; i++)
        TestRandomSteps(i, 500);
    ForgetLayouts();
    return HOST_CHECK_DONE();
}
