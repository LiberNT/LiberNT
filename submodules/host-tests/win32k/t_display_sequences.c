/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every order in which monitors and devices of three displays go and come back leaves a usable desktop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>

/* The last one is the disconnected display, which has no device */
#define DISPLAY_COUNT 4
#define DISCONNECTED 3
#define EngDeviceIoControl DriverIoControl
#define EngpIsDisplayAttached NeverAttached
#define EngpFindGraphicsDevice FindInOrder
#define EngpReleaseRemovedGraphicsDevices ReleaseNothing
#define PDEVOBJ_bAttachDisplay AttachDisplay
#define UserAttachMonitor IgnoreAttachMonitor
#define UserDetachMonitor IgnoreDetachMonitor
#define UserSetPrimaryMonitor IgnoreSetPrimaryMonitor
#define UserSetMonitorDevice IgnoreSetMonitorDevice
#include "win32k_displays.h"
#undef EngDeviceIoControl
#undef EngpIsDisplayAttached
#undef EngpFindGraphicsDevice
#undef EngpReleaseRemovedGraphicsDevices
#undef PDEVOBJ_bAttachDisplay
#undef UserAttachMonitor
#undef UserDetachMonitor
#undef UserSetPrimaryMonitor
#undef UserSetMonitorDevice

#define EVENTS 14
#define ALL 7

static const char *const Names[EVENTS] = { "monitor 0", "monitor 1", "monitor 2", "device 0", "device 1", "device 2", "internal",
                                           "external", "extend", "duplicate", "no monitors", "all monitors", "all devices", "event" };
static BOOL Gone[DISPLAY_COUNT];
/* Displays that cannot join the desktop */
static ULONG FailMask;
static PDEVOBJ ParkedPdev;
static ULONG Sequence[8], Length, Meanwhile, MeanwhileAt, MeanwhileIn, Failures;

ULONG gulRemoteSessionId = MAXULONG;
PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;

NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }
BOOL EngpIsDisplayAttached(PGRAPHICS_DEVICE pGraphicsDevice) { return IndexOfDevice(pGraphicsDevice) != DISCONNECTED; }

/* The monitor list, as monitor.c keeps it */
static struct { HDEV hDev; BOOL IsPrimary; } Monitors[DISPLAY_COUNT + 1];
static ULONG cMonitors;

static ULONG FindMonitor(HDEV hDev)
{
    ULONG i;

    for (i = 0; i < cMonitors && Monitors[i].hDev != hDev; i++);
    return i;
}

NTSTATUS NTAPI UserAttachMonitor(HDEV hDev)
{
    ASSERT(cMonitors < RTL_NUMBER_OF(Monitors));
    Monitors[cMonitors].hDev = hDev;
    Monitors[cMonitors].IsPrimary = cMonitors == 0;
    cMonitors++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI UserDetachMonitor(HDEV hDev)
{
    ULONG i = FindMonitor(hDev);

    if (i == cMonitors)
        return STATUS_INVALID_PARAMETER;
    if (Monitors[i].IsPrimary && i + 1 < cMonitors)
        Monitors[i + 1].IsPrimary = TRUE;
    for (cMonitors--; i < cMonitors; i++)
        Monitors[i] = Monitors[i + 1];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI UserSetMonitorDevice(HDEV hDevOld, HDEV hDevNew)
{
    ULONG i = FindMonitor(hDevOld);

    if (i == cMonitors)
        return STATUS_INVALID_PARAMETER;
    Monitors[i].hDev = hDevNew;
    return STATUS_SUCCESS;
}

VOID NTAPI UserSetPrimaryMonitor(HDEV hDev)
{
    ULONG i;

    for (i = 0; FindMonitor(hDev) != cMonitors && i < cMonitors; i++)
        Monitors[i].IsPrimary = Monitors[i].hDev == hDev;
}

static const char *Describe(void)
{
    static char Text[256];
    int Used = 0;
    ULONG i;

    for (i = 0; i < Length; i++)
        Used += snprintf(Text + Used, sizeof(Text) - Used, "%s%s", i ? ", " : "", Names[Sequence[i]]);
    if (Meanwhile < EVENTS)
        Used += snprintf(Text + Used, sizeof(Text) - Used, " + %s during %u (%u)", Names[Meanwhile], MeanwhileIn + 1, MeanwhileAt);
    if (FailMask != 0)
        snprintf(Text + Used, sizeof(Text) - Used, ", attaches of %#x fail", FailMask);
    return Text;
}

#define CHECK_STATE(Condition, Format, ...) \
    do { if (!(Condition) && Failures++ < 60) HOST_CHECK_MSG(FALSE, "%s: " Format, Describe(), ##__VA_ARGS__); } while (0)

PGRAPHICS_DEVICE NTAPI EngpFindGraphicsDevice(PUNICODE_STRING Name, ULONG Index)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        if (Gone[i] || (Name != NULL && wcscmp(Devices[i].szWinDeviceName, Name->Buffer) != 0))
            continue;
        if (Name != NULL || Index-- == 0)
            return &Devices[i];
    }
    return NULL;
}

DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    BOOL WasOn;
    DWORD Error;

    *Returned = 0;
    if (Device == NULL)
        return ERROR_INVALID_HANDLE;
    WasOn = SourceOn[IndexOfDevice(Device)];
    Error = DriverIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
    if (WasOn != SourceOn[IndexOfDevice(Device)])
    {
        InterlockedExchange(&((PGRAPHICS_DEVICE)Device)->lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
    }
    return Error;
}

PGRAPHICS_DEVICE NTAPI EngpGetDisconnectedGraphicsDevice(VOID)
{
    Gone[DISCONNECTED] = FALSE;
    SourceOn[DISCONNECTED] = TRUE;
    return &Devices[DISCONNECTED];
}

BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return pGraphicsDevice->DeviceObject == NULL; }

VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID)
{
    if (DesktopDisplay(DISCONNECTED) != NULL)
        return;
    Gone[DISCONNECTED] = TRUE;
    ForgetPrimary(DISCONNECTED);
}

VOID NTAPI EngpReleaseRemovedGraphicsDevices(VOID)
{
    ULONG i;

    for (i = 0; i < DISCONNECTED; i++)
    {
        if (Removed[i] && DesktopDisplay(i) == NULL && (gppdevDetached == NULL || gppdevDetached->pGraphicsDevice != &Devices[i]))
        {
            Gone[i] = TRUE;
            ForgetPrimary(i);
        }
    }
}

BOOL NTAPI PDEVOBJ_bMoveToDisplay(PPDEVOBJ ppdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ASSERT(ppdev == &GlobalPdev && gpmdev->cDev == 1 && gppdevDetached == NULL);
    ASSERT(pGraphicsDevice != ppdev->pGraphicsDevice && !Gone[IndexOfDevice(pGraphicsDevice)]);
    ASSERT(pGraphicsDevice->DeviceObject == NULL || SourceOn[IndexOfDevice(pGraphicsDevice)]);
    if (FailMask & (1u << IndexOfDevice(pGraphicsDevice)))
        return FALSE;
    ParkedPdev.pGraphicsDevice = ppdev->pGraphicsDevice;
    ParkedPdev.pGraphicsDevice->StateFlags &= ~(DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE);
    pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    ppdev->pGraphicsDevice = pGraphicsDevice;
    SetMode(ppdev, pdm);
    gppdevDetached = &ParkedPdev;
    return TRUE;
}

BOOL NTAPI PDEVOBJ_bAttachDisplay(PMDEVOBJ *ppmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm, PPDEVOBJ *pppdevDisplay)
{
    ASSERT(!Gone[IndexOfDevice(pGraphicsDevice)]);
    return !(FailMask & (1u << IndexOfDevice(pGraphicsDevice))) && AttachDisplay(ppmdev, pGraphicsDevice, pdm, pppdevDisplay);
}

BOOL NTAPI PDEVOBJ_bReturnToDetachedDisplay(PPDEVOBJ ppdev) { return FALSE; }
VOID NTAPI PDEVOBJ_vReleaseDetachedDisplay(VOID) { gppdevDetached = NULL; }

BOOL NTAPI MDEVOBJ_bNewDisplayMode(PMDEVOBJ pmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    ULONG i;

    pdm->dmPosition.x = pdm->dmPosition.y = 0;
    for (i = 0; i < pmdev->cDev; i++)
        pdm->dmPosition.x = max(pdm->dmPosition.x, pmdev->dev[i].ppdev->pdmwDev->dmPosition.x + (LONG)pmdev->dev[i].ppdev->pdmwDev->dmPelsWidth);
    pdm->dmFields |= DM_POSITION;
    return TRUE;
}

ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 0; }

NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR Name, PLUID Luid, PULONG Source)
{
    Luid->LowPart = 1;
    Luid->HighPart = 0;
    *Source = Name[wcslen(Name) - 1] - L'0';
    return STATUS_SUCCESS;
}

static VOID MonitorEvent(ULONG i)
{
    if (!Gone[i])
        InterlockedExchange(&Devices[i].lMonitorEvent, 1);
    UserQueueDisplayConfigurationUpdate();
}

/* As EngpGraphicsDeviceNotification does it, or as the new device is listed */
static VOID ToggleDevice(ULONG i)
{
    if (Removed[i] && !Gone[i])
        return;
    if (Removed[i])
    {
        Removed[i] = Gone[i] = FALSE;
        SourceOn[i] = TRUE;
        Devices[i].StateFlags = 0;
        Devices[i].bSourceOff = Devices[i].bSourceOnToJoin = Devices[i].bLeftThisSession = FALSE;
        MonitorEvent(i);
        return;
    }
    Removed[i] = TRUE;
    if (gpmdev->cDev == 1 && DesktopDisplay(i) != NULL)
        UserQueueDisplayDetach();
    MonitorEvent(i);
}

static VOID Hardware(ULONG Event)
{
    ULONG i;

    if (Event < 3)
    {
        Lost[Event] = !Lost[Event];
        MonitorEvent(Event);
    }
    else if (Event < 6)
    {
        ToggleDevice(Event - 3);
    }
    else if (Event == 10 || Event == 11)
    {
        for (i = 0; i < DISCONNECTED; i++)
        {
            Lost[i] = Event == 10;
            MonitorEvent(i);
        }
    }
    else if (Event == 12)
    {
        for (i = 0; i < DISCONNECTED; i++)
            ToggleDevice(i);
    }
    else
    {
        UserQueueDisplayConfigurationUpdate();
    }
}

static VOID SecondEvent(VOID)
{
    if (MeanwhileAt-- != 0)
        return;
    Unlocked = NULL;
    MeanwhileAt = 0;
    Hardware(Meanwhile);
}

static VOID Settle(VOID)
{
    ULONG Passes;

    for (Passes = 0; (gUserDisplayDetachPending != 0 || gUserDisplayConfigurationPending != 0) && Passes < 30; Passes++)
        co_UserProcessDisplayConfigurationUpdate();
    CHECK_STATE(Passes < 12, "%u updates", Passes);
}

static VOID CheckState(VOID)
{
    ULONG i, j, cMain = 0, cPrimary = 0, Usable = 0, On = 0;
    RECTL Rect[DISPLAY_COUNT];
    BOOL Origin = FALSE, Duplicate = FALSE;

    CHECK_STATE(gpmdev->cDev >= 1 && gppdevDetached == NULL && gpDisplayJoinThread == NULL && gDisplayBatch == DisplayBatchNone, "a change is left open");
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        BOOL Desk = DesktopDisplay(i) != NULL;

        CHECK_STATE(!!(Devices[i].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == Desk || Gone[i], "flags of display %u", i);
        CHECK_STATE(!Desk || (!Removed[i] && !Gone[i]), "display %u is gone but on the desktop", i);
        CHECK_STATE(!Desk || SourceOn[i], "source %u is off but on the desktop", i);
        CHECK_STATE(!Devices[i].bSourceOnToJoin, "source %u is still on to join", i);
        cMain += !Gone[i] && (Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        CHECK_STATE(!(Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) || Desk || Gone[i], "main display %u is off the desktop", i);
        if (i != DISCONNECTED)
            Usable |= (ULONG)(!Removed[i] && !Lost[i]) << i;
        On |= (ULONG)Desk << i;
    }
    CHECK_STATE(cMain == 1, "%u main displays", cMain);
    CHECK_STATE(!(On & (1 << DISCONNECTED)) || gpmdev->cDev == 1, "the disconnected display is on a desktop of %u", gpmdev->cDev);
    if (FailMask == 0)
        CHECK_STATE(Usable == 0 || (On & Usable) != 0, "the desktop is on %#x, but only %#x can show it", On, Usable);
    if ((On & Usable) != 0)
        CHECK_STATE((On & ~Usable) == 0 || FailMask != 0, "displays %#x without a monitor stay beside %#x", On & ~Usable, On & Usable);
    MultiDisplayRect(gpmdev->dev[0].ppdev, &Rect[0]);
    CHECK_STATE(gpmdev->cDev > 1 || (Rect[0].left == 0 && Rect[0].top == 0), "the only display is at %d,%d", (int)Rect[0].left, (int)Rect[0].top);
    CHECK_STATE(cMonitors == gpmdev->cDev, "%u monitors on a desktop of %u", cMonitors, gpmdev->cDev);
    for (i = 0; i < cMonitors; i++)
    {
        for (j = 0; j < gpmdev->cDev && (HDEV)gpmdev->dev[j].ppdev != Monitors[i].hDev; j++);
        CHECK_STATE(j < gpmdev->cDev, "monitor %u is not of the desktop", i);
        cPrimary += Monitors[i].IsPrimary;
    }
    CHECK_STATE(cPrimary == 1, "%u main monitors", cPrimary);
    for (i = 0; i < Length; i++)
        Duplicate |= Sequence[i] == 9;
    for (i = 0; i < gpmdev->cDev; i++)
    {
        MultiDisplayRect(gpmdev->dev[i].ppdev, &Rect[i]);
        Origin |= Rect[i].left == 0 && Rect[i].top == 0;
        for (j = 0; j < i; j++)
        {
            CHECK_STATE(RtlEqualMemory(&Rect[i], &Rect[j], sizeof(Rect[i])) || Rect[i].left >= Rect[j].right || Rect[j].left >= Rect[i].right ||
                        Rect[i].top >= Rect[j].bottom || Rect[j].top >= Rect[i].bottom, "displays overlap");
        }
    }
    CHECK_STATE(Origin || gpmdev->cDev == 1 || (On & Usable) == 0, "no display is at the origin");
    CHECK_STATE(gpmdev->cDev == 1 || (On & Usable) == 0 || MultiLayoutValid(Rect, gpmdev->cDev), "the displays have a gap");
    for (i = 0; i < gpmdev->cDev; i++)
    {
        for (j = 0; j < i; j++)
            CHECK_STATE(Duplicate || (On & Usable) == 0 || !MultiLayoutSame(&Rect[i], &Rect[j]), "two displays show the same without being asked to");
    }
    CHECK_STATE(GlobalPdev.cPdevRefs == 1 && Pdevs[0].cPdevRefs == 1 && Pdevs[1].cPdevRefs == 1 && Pdevs[2].cPdevRefs == 1 && Cursor == &Cursor,
                "something is held");
}

static VOID Begin(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        if (gapDisplayLayouts[i] != NULL)
            ExFreePoolWithTag(gapDisplayLayouts[i], USERTAG_DISPLAYINFO);
        gapDisplayLayouts[i] = NULL;
    }
    giNextDisplayLayout = 0;
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Unarranged[i] = i != DISCONNECTED;
        Gone[i] = i == DISCONNECTED;
    }
    gppdevDetached = NULL;
    gbDisplayMoveFailed = FALSE;
    Unlocked = NULL;
    gUserDisplayDetachPending = gUserDisplayConfigurationPending = 0;
    StartDesktop(3);
    cMonitors = 0;
    for (i = 0; i < gpmdev->cDev; i++)
        UserAttachMonitor((HDEV)gpmdev->dev[i].ppdev);
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].StateFlags = 0;
}

typedef struct { ULONG On; LONG Left[DISPLAY_COUNT], Top[DISPLAY_COUNT]; ULONG Main; } LAYOUT;

static LAYOUT ReadLayout(VOID)
{
    LAYOUT Layout;
    RECTL Rect;
    ULONG i;

    RtlZeroMemory(&Layout, sizeof(Layout));
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        if (DesktopDisplay(i) == NULL)
            continue;
        MultiDisplayRect(DesktopDisplay(i), &Rect);
        Layout.On |= 1u << i;
        Layout.Left[i] = Rect.left;
        Layout.Top[i] = Rect.top;
        if (Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
            Layout.Main = i;
    }
    return Layout;
}

/* Only the first display is off. Displays go in any order and come back in any order, and each is where it was */
static VOID CheckExternalReturns(BOOL ByDevice)
{
    static const UCHAR Orders[][2] = { { 0, 0 }, { 1, 1 }, { 2, 2 }, { 1, 2 }, { 2, 1 }, { 0, 1 }, { 0, 2 } };
    LAYOUT Before, After;
    ULONG Order, Back, i, Go[2], Count;

    CHECK_STATE(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS, "the external displays cannot be chosen");
    Settle();
    CheckState();
    Before = ReadLayout();
    CHECK_STATE(Before.On == 6 && Before.Main == 1 && Before.Left[1] == 0 && Before.Left[2] == 1360,
                "external: displays %#x, main %u, at %d and %d", Before.On, Before.Main, (int)Before.Left[1], (int)Before.Left[2]);
    for (Order = 0; Order < RTL_NUMBER_OF(Orders); Order++)
    {
        /* The choice was not saved, so a card that is new to the session joins; t_unplugged_only_display.c saves it */
        if (ByDevice && Orders[Order][0] == 0)
            continue;
        for (Back = 0; Back < 2; Back++)
        {
            Go[0] = Orders[Order][0];
            Go[1] = Orders[Order][1];
            Count = Go[0] == Go[1] ? 1 : 2;
            for (i = 0; i < 2 * Count; i++)
            {
                Hardware((ByDevice ? 3 : 0) + (i < Count ? Go[i] : Go[Back ? 2 * Count - 1 - i : i - Count]));
                Settle();
                CheckState();
            }
            After = ReadLayout();
            CHECK_STATE(RtlEqualMemory(&Before, &After, sizeof(Before)),
                        "external, %s %u and %u gone and back %u: displays %#x instead of %#x, main %u, at %d and %d", ByDevice ? "device" : "monitor",
                        Go[0], Go[1], Back, After.On, Before.On, After.Main, (int)After.Left[1], (int)After.Left[2]);
        }
    }
}

static VOID RunSequence(VOID)
{
    static const UINT32 Topologies[] = { SDC_TOPOLOGY_INTERNAL, SDC_TOPOLOGY_EXTERNAL, SDC_TOPOLOGY_EXTEND, SDC_TOPOLOGY_CLONE };
    ULONG i, At = MeanwhileAt, Fails;

    Begin();
    for (i = 0; i < Length; i++)
    {
        if (i == MeanwhileIn && Meanwhile < EVENTS)
            Unlocked = SecondEvent;
        if (Sequence[i] >= 6 && Sequence[i] < 10)
            (VOID)UserSetDisplayTopology(Topologies[Sequence[i] - 6], TRUE, FALSE);
        else
            Hardware(Sequence[i]);
        Settle();
        Unlocked = NULL;
        MeanwhileAt = At;
        CheckState();
    }

    /* Whatever happened, with everything back an extended desktop shows all three */
    Fails = FailMask;
    FailMask = 0;
    for (i = 0; i < DISCONNECTED; i++)
    {
        Lost[i] = FALSE;
        if (Removed[i])
            ToggleDevice(i);
        MonitorEvent(i);
    }
    Settle();
    CheckState();
    CHECK_STATE(UserSetDisplayTopology(SDC_TOPOLOGY_EXTEND, TRUE, FALSE) == ERROR_SUCCESS, "the desktop cannot be extended at the end");
    Settle();
    CheckState();
    CHECK_STATE(gpmdev->cDev == 3, "%u displays at the end", gpmdev->cDev);
    if (Length <= 2 && Meanwhile == EVENTS && Fails == 0)
    {
        CheckExternalReturns(FALSE);
        CheckExternalReturns(TRUE);
    }
    FailMask = Fails;
}

static ULONG RunAll(ULONG cEvents)
{
    ULONG i, n, Count = 1, Rest;

    Length = cEvents;
    for (i = 0; i < cEvents; i++)
        Count *= EVENTS;
    for (n = 0; n < Count; n++)
    {
        for (i = 0, Rest = n; i < cEvents; i++, Rest /= EVENTS)
            Sequence[i] = Rest % EVENTS;
        RunSequence();
    }
    return Count;
}

int main(int argc, char **argv)
{
    static const ULONG Staggered[][6] = { { 0, 1, 2, 0, 2, 1 }, { 0, 1, 2, 1, 2, 0 }, { 0, 1, 2, 2, 1, 0 }, { 2, 1, 0, 1, 0, 2 }, { 1, 0, 2, 2, 0, 1 }, { 0, 2, 1, 1, 2, 0 } };
    ULONG i, Total = 0, Depth = argc > 1 ? (ULONG)atoi(argv[1]) : 4;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    Meanwhile = EVENTS;
    for (i = 1; i <= Depth; i++)
        Total += RunAll(i);
    /* The monitors go one after another and come back in another order */
    for (i = 0; i < RTL_NUMBER_OF(Staggered); i++)
    {
        Length = RTL_NUMBER_OF(Staggered[i]);
        RtlCopyMemory(Sequence, Staggered[i], sizeof(Staggered[i]));
        RunSequence();
        Total++;
    }
    for (FailMask = 1; FailMask <= ALL; FailMask++)
    {
        for (i = 1; i < Depth; i++)
            Total += RunAll(i);
    }
    FailMask = 0;
    for (Meanwhile = 0; Meanwhile < EVENTS; Meanwhile++)
    {
        if (Meanwhile >= 6 && Meanwhile < 10)
            continue;
        for (MeanwhileAt = 0; MeanwhileAt < 4; MeanwhileAt++)
        {
            for (i = 1; i < Depth; i++)
            {
                for (MeanwhileIn = 0; MeanwhileIn < i; MeanwhileIn++)
                    Total += RunAll(i);
            }
        }
    }
    HOST_CHECK_MSG(Failures == 0, "%u failures in %u sequences", Failures, Total);
    printf("%u sequences\n", Total);
    return HOST_CHECK_DONE();
}
