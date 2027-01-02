/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Screen reads waiting for the compositor's mirror, and protected windows left out of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/dwmread.c"
#include <hostrt.h>
#include <string.h>
#include "flipcalls.h"

#define MEMORY_DC ((HDC)(ULONG_PTR)0x3008)
#define SCREEN_DC ((HDC)(ULONG_PTR)0x3014)
#define WINDOW_DC ((HDC)(ULONG_PTR)0x3018)
#define CHILD_HANDLE ((HWND)(ULONG_PTR)0x1006)
#define WIDTH 6
#define HEIGHT 4

typedef VOID (*WAIT_HOOK)(VOID);

static W32K_COMPOSE_SESSION State;
static LONG LockDepth;
static LONG DamageLocks;
static ULONG Wakes;
static PEPROCESS CurrentProcess;
static int AppProcessObject, DwmProcessObject;
static W32K_WINDOW DesktopWindow, Window, Child, Other;
static W32K_PROCESS AppW32Process, OtherW32Process;
static W32K_THREAD OwnerThread;
static W32K_RGN Hidden;
static int DesktopObject;
static BOOLEAN RegionFails;
static PW32K_WINDOW DroppedPicture;
static ULONG CopyDrops;
static RECTL LastDamage;
static ULONG WindowDamages;
static ULONG WaitCalls;
static NTSTATUS EarlyStatus;
static WAIT_HOOK WaitHook;
static KPROCESSOR_MODE PreviousMode = UserMode;
static ULONG ScreenDcCalls;
static ULONG PresentWaits;
static WAIT_HOOK NextHook;
static ULONG FrameRequest;

PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return PreviousMode; }

BOOLEAN W32kIsDisplayDc(HDC Handle, PBOOLEAN Screen)
{
    HOST_CHECK_MSG(LockDepth == 0, "the source DC is looked at under the user lock");
    ScreenDcCalls++;
    *Screen = Handle == SCREEN_DC;
    return Handle == SCREEN_DC || Handle == WINDOW_DC;
}

HWND NTAPI NtUserWindowFromDC(HDC Handle)
{
    HOST_CHECK(LockDepth == 0 && Handle == WINDOW_DC);
    return CHILD_HANDLE;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    HOST_CHECK(LockDepth == 1 && Handle == CHILD_HANDLE);
    return &Child;
}

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Target)
{
    HOST_CHECK(LockDepth == 1 && Target == &Child);
    return &Window;
}

PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &AppW32Process; }
PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return (PW32K_DESKTOP)&DesktopObject; }

PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Object)
{
    HOST_CHECK(Object == (PW32K_DESKTOP)&DesktopObject);
    return &DesktopWindow;
}

VOID W32kDropPicture(PW32K_COMPOSE_SESSION Session, PW32K_WINDOW Target)
{
    HOST_CHECK(Session == &State && LockDepth == 1);
    DroppedPicture = Target;
}

VOID W32kWakeForRead(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State && LockDepth == 1);
    Wakes++;
}

VOID W32kDropScreenCopy(VOID)
{
    HOST_CHECK(LockDepth == 1);
    CopyDrops++;
}

BOOLEAN W32kGetWindowScreenRegion(PW32K_WINDOW Target, PW32K_RGN Region)
{
    HOST_CHECK_MSG(LockDepth == 1, "a window region is read without the user lock");
    if (RegionFails)
        return FALSE;
    W32kRgnInitialize(Region);
    W32kRgnSetRect(Region, Target->WindowRect.left, Target->WindowRect.top, Target->WindowRect.right,
                   Target->WindowRect.bottom);
    return TRUE;
}

VOID NTAPI W32kRgnInitialize(PW32K_RGN Rgn) { RtlZeroMemory(Rgn, sizeof(*Rgn)); }
VOID NTAPI W32kRgnFree(PW32K_RGN Rgn) { UNREFERENCED_PARAMETER(Rgn); }

VOID NTAPI W32kRgnSetRect(PW32K_RGN Rgn, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rgn->Count = 1;
    Rgn->Extents.left = Left;
    Rgn->Extents.top = Top;
    Rgn->Extents.right = Right;
    Rgn->Extents.bottom = Bottom;
}

BOOLEAN NTAPI W32kRgnCombine(PW32K_RGN Dst, const W32K_RGN *A, const W32K_RGN *B, INT Mode)
{
    HOST_CHECK(Dst == A && Mode == RGN_OR);
    Dst->Extents = B->Extents;
    Dst->Count++;
    return TRUE;
}

NTSTATUS W32kWaitForComposedScreen(PLARGE_INTEGER Timeout)
{
    (VOID)Timeout;
    HOST_CHECK_MSG(LockDepth == 0, "the screen read waits for the present holding the user lock");
    PresentWaits++;
    return STATUS_SUCCESS;
}
PEPROCESS PsGetCurrentProcess(VOID) { return CurrentProcess; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
    LockDepth++;
}

VOID NTAPI W32kEnterUserShared(VOID) { W32kEnterUserExclusive(); }

VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK(LockDepth == 1);
    LockDepth--;
}

VOID W32kLockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State && DamageLocks == 0 && LockDepth == 1);
    DamageLocks++;
}

VOID W32kUnlockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State && DamageLocks == 1);
    DamageLocks--;
}

VOID W32kAddDamageLocked(PW32K_COMPOSE_SESSION Session, const RECTL *Rect, BOOLEAN Full)
{
    HOST_CHECK(Session == &State && DamageLocks == 1 && !Full);
    if (Rect != NULL)
    {
        WindowDamages++;
        LastDamage = *Rect;
        return;
    }
    Wakes++;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                               PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(WaitReason == WrUserRequest);
    HOST_CHECK_MSG(WaitMode == UserMode, "a window read cannot be interrupted by its thread's termination");
    HOST_CHECK(!Alertable && Timeout == NULL);
    HOST_CHECK_MSG(LockDepth == 0, "a window read waits holding the user lock");
    HOST_CHECK_MSG(Header->SignalState == 0, "the read is done before the compositor answers");
    WaitCalls++;
    if (WaitHook != NULL)
        WaitHook();
    return Header->SignalState != 0 ? STATUS_WAIT_0 : EarlyStatus;
}

static VOID Reset(VOID)
{
    HOST_CHECK(IsListEmpty(&State.ScreenReads));
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    Window.DisplayAffinity = WDA_NONE;
    Window.WindowRect.left = 100;
    Window.WindowRect.top = 200;
    Window.WindowRect.right = 100 + WIDTH;
    Window.WindowRect.bottom = 200 + HEIGHT;
    Wakes = 0;
    WaitCalls = 0;
    EarlyStatus = STATUS_USER_APC;
    WaitHook = NULL;
}

static PW32K_SCREEN_READ ScreenHead(VOID)
{
    HOST_CHECK(!IsListEmpty(&State.ScreenReads));
    return CONTAINING_RECORD(State.ScreenReads.Flink, W32K_SCREEN_READ, Link);
}

static VOID ReadScreen(HDC Source)
{
    BOOLEAN WindowDc = W32kPrepareScreenRead(Source, &Hidden);

    HOST_CHECK_MSG(!WindowDc || (Source == WINDOW_DC && PreviousMode == UserMode), "a read that needs no picture asks for one");
    HOST_CHECK(LockDepth == 0 && DamageLocks == 0);
}

static ULONG FillScreenRead(ULONG Dirty, ULONG Held)
{
    DWM_FRAME_HEADER Frame;

    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Dirty = Dirty;
    Frame.Held = Held;
    W32kEnterUserExclusive();
    W32kFillFrameScreenRead(&State, &Frame);
    W32kLeaveUser();
    return Frame.ScreenReadRequest;
}

static BOOLEAN CopyFails;
static VOID ResetScreen(VOID);

static VOID ReportMirror(BOOLEAN Mirror, ULONG Served)
{
    if (Served != 0 && !CopyFails)
        W32kScreenCopyStored(Served, 0);
    W32kEnterUserExclusive();
    W32kTakeScreenReadInput(&State, Mirror ? DWM_MIRROR_POSSIBLE | DWM_MIRROR_NEEDED : DWM_MIRROR_POSSIBLE, Served);
    W32kLeaveUser();
}

static VOID MirrorTheRequest(VOID)
{
    HOST_CHECK_MSG(ScreenHead()->Request == State.NextScreenRead, "the read does not carry the newest request");
    FrameRequest = FillScreenRead(1, 0);
    HOST_CHECK_MSG(FrameRequest == State.NextScreenRead, "the frame asks for mirror %lu", (unsigned long)FrameRequest);
    HOST_CHECK_MSG(!State.MirrorCurrent, "a changed frame leaves the old mirror current");
    ReportMirror(TRUE, 0);
    HOST_CHECK_MSG(!IsListEmpty(&State.ScreenReads), "a report of no mirror answers the read");
    ReportMirror(TRUE, FrameRequest + 1);
    HOST_CHECK_MSG(!IsListEmpty(&State.ScreenReads), "a mirror of a request never made answers the read");
    ReportMirror(TRUE, FrameRequest);
    HOST_CHECK_MSG(IsListEmpty(&State.ScreenReads), "the mirror does not answer the read");
    HOST_CHECK(State.MirrorCurrent);
}

static VOID SecondReadThenMirror(VOID)
{
    WaitHook = NextHook;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(IsListEmpty(&State.ScreenReads), "the second read is left queued");
}

static VOID MirrorEachInTurn(VOID)
{
    PW32K_SCREEN_READ First = ScreenHead();
    ULONG Second = State.NextScreenRead;

    HOST_CHECK(First->Link.Flink != &State.ScreenReads);
    FrameRequest = FillScreenRead(1, 0);
    HOST_CHECK_MSG(FrameRequest == Second, "the frame does not ask for the newest read");
    ReportMirror(TRUE, First->Request);
    HOST_CHECK_MSG(!IsListEmpty(&State.ScreenReads) && ScreenHead()->Request == Second,
                   "the mirror of the first read answers the second");
    ReportMirror(TRUE, Second);
    HOST_CHECK(IsListEmpty(&State.ScreenReads));
}

static VOID AnswerUnchanged(VOID)
{
    HOST_CHECK_MSG(FillScreenRead(0, 0) == 0, "an unchanged frame asks for a mirror that is still current");
    HOST_CHECK_MSG(IsListEmpty(&State.ScreenReads), "an unchanged frame leaves the read waiting");
}

static VOID AskHeld(VOID)
{
    FrameRequest = FillScreenRead(0, 1);
    HOST_CHECK_MSG(FrameRequest == State.NextScreenRead, "a held frame does not ask for the mirror");
    ReportMirror(TRUE, FrameRequest);
}

static VOID MirrorTurnedOff(VOID)
{
    ReportMirror(FALSE, 0);
    HOST_CHECK_MSG(IsListEmpty(&State.ScreenReads), "the read waits for a compositor that no longer mirrors");
    HOST_CHECK(!State.ScreenMirror && !State.MirrorCurrent);
}

static VOID ChangeDisplay(VOID)
{
    W32kEnterUserExclusive();
    W32kDiscardScreenCopy(&State);
    W32kLeaveUser();
}

static VOID ChangeDisplayWhileMirrored(VOID)
{
    ULONG Old = FillScreenRead(1, 0);

    ChangeDisplay();
    HOST_CHECK(State.CopyStamp == 0 && !State.MirrorCurrent);
    ReportMirror(TRUE, Old);
    HOST_CHECK_MSG(!IsListEmpty(&State.ScreenReads) && !State.MirrorCurrent,
                   "a copy the display change freed answers the read");
    FrameRequest = FillScreenRead(1, 0);
    HOST_CHECK_MSG(FrameRequest != 0 && FrameRequest != Old, "the read does not ask again after the display change");
    ReportMirror(TRUE, FrameRequest);
    HOST_CHECK(IsListEmpty(&State.ScreenReads) && State.MirrorCurrent);
}

static VOID MirrorWithoutCopy(VOID)
{
    CopyFails = TRUE;
    FrameRequest = FillScreenRead(1, 0);
    ReportMirror(TRUE, FrameRequest);
    CopyFails = FALSE;
    HOST_CHECK_MSG(IsListEmpty(&State.ScreenReads), "a compositor that cannot copy the screen leaves the read waiting");
    HOST_CHECK_MSG(!State.MirrorCurrent, "a report without a copy counts as one");
}

/* The compositor reports the last answered read with every frame */
static VOID TestRepeatedReports(VOID)
{
    ULONG Last;

    ResetScreen();
    WaitHook = MirrorTheRequest;
    ReadScreen(SCREEN_DC);
    Last = FrameRequest;
    HOST_CHECK(State.MirrorCurrent);
    HOST_CHECK(FillScreenRead(1, 0) == 0 && !State.MirrorCurrent);
    ReportMirror(TRUE, Last);
    HOST_CHECK_MSG(!State.MirrorCurrent, "a repeated report makes the old copy current");
    ReportMirror(TRUE, Last - 1);
    ReportMirror(TRUE, Last + 1);
    ReportMirror(TRUE, Last + 0x80000000);
    HOST_CHECK_MSG(!State.MirrorCurrent && State.ServedScreenRead == Last, "a request never sent is answered");

    WaitHook = MirrorTheRequest;
    ReadScreen(SCREEN_DC);
    Last = FrameRequest;
    ChangeDisplay();
    ReportMirror(TRUE, Last);
    HOST_CHECK_MSG(!State.MirrorCurrent, "the copy from before a display change is current");

    WaitHook = ChangeDisplayWhileMirrored;
    ReadScreen(SCREEN_DC);
    HOST_CHECK(WaitCalls == 3);
    HOST_CHECK(State.MirrorCurrent);
    W32kEnterUserExclusive();
    W32kCompositionContentTaken();
    W32kLeaveUser();
    HOST_CHECK_MSG(!State.MirrorCurrent, "the copy from before new composition content counts as current");
    HOST_CHECK_MSG(State.ContentTaken, "DwmFlush does not learn of content taken into a frame");
    WaitHook = MirrorWithoutCopy;
    ReadScreen(SCREEN_DC);
    HOST_CHECK(WaitCalls == 4);

    State.NextScreenRead = State.ServedScreenRead = 0xFFFFFFFF;
    WaitHook = ChangeDisplayWhileMirrored;
    ReadScreen(SCREEN_DC);
    HOST_CHECK(WaitCalls == 5 && State.NextScreenRead == 2 && State.ServedScreenRead == 2);
}

static VOID FrameLeavesOut(BOOLEAN Excluded)
{
    W32kEnterUserExclusive();
    W32kSetCopyLeavesOut(&State, Excluded);
    W32kLeaveUser();
}

static VOID DetachScreenReads(VOID)
{
    W32kEnterUserExclusive();
    W32kFailScreenReads(&State);
    W32kLeaveUser();
}

static VOID ResetScreen(VOID)
{
    Reset();
    State.ScreenMirror = TRUE;
    State.MirrorCurrent = TRUE;
    State.Damaged = TRUE;
    ScreenDcCalls = 0;
    PresentWaits = 0;
}

static VOID CheckNoScreenWait(const char *What, ULONG DcCalls)
{
    HOST_CHECK_MSG(Wakes == 0 && WaitCalls == 0 && PresentWaits == 0 && IsListEmpty(&State.ScreenReads),
                   "%s: the read waits", What);
    HOST_CHECK_MSG(ScreenDcCalls == DcCalls, "%s: the source DC is looked at %lu times", What,
                   (unsigned long)ScreenDcCalls);
}

static VOID TestScreenReads(VOID)
{
    ULONG Allocations;

    ResetScreen();
    ReadScreen(NULL);
    CheckNoScreenWait("no source", 0);
    PreviousMode = KernelMode;
    ReadScreen(SCREEN_DC);
    PreviousMode = UserMode;
    CheckNoScreenWait("kernel caller", 0);
    LockDepth = 1;
    W32kPrepareScreenRead(SCREEN_DC, &Hidden);
    LockDepth = 0;
    CheckNoScreenWait("user lock held", 0);
    ReadScreen(MEMORY_DC);
    CheckNoScreenWait("memory DC", 1);
    State.Compositor = NULL;
    ReadScreen(SCREEN_DC);
    CheckNoScreenWait("no compositor", 2);
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    ReadScreen(SCREEN_DC);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    CheckNoScreenWait("the compositor itself", 3);
    State.Damaged = FALSE;
    ReadScreen(SCREEN_DC);
    CheckNoScreenWait("current mirror", 4);

    State.ScreenMirror = FALSE;
    State.Damaged = TRUE;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(PresentWaits == 1 && WaitCalls == 0 && IsListEmpty(&State.ScreenReads),
                   "a screen the driver captures itself does not wait for the present");

    ResetScreen();
    Allocations = HostPoolAllocations - HostPoolFrees;
    State.NextScreenRead = State.ServedScreenRead = 0;
    WaitHook = MirrorTheRequest;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(Wakes == 1 && WaitCalls == 1 && FrameRequest == 1, "the damaged screen read is not mirrored first");
    State.Damaged = FALSE;
    State.MirrorCurrent = FALSE;
    WaitHook = MirrorTheRequest;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(WaitCalls == 2 && FrameRequest == 2, "a read after a changed frame does not wait for its mirror");
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);

    ResetScreen();
    State.NextScreenRead = State.ServedScreenRead = 0xFFFFFFFE;
    NextHook = MirrorEachInTurn;
    WaitHook = SecondReadThenMirror;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(WaitCalls == 2 && State.NextScreenRead == 1, "the request serial does not skip 0 (%lu)",
                   (unsigned long)State.NextScreenRead);

    ResetScreen();
    WaitHook = AnswerUnchanged;
    ReadScreen(SCREEN_DC);
    HOST_CHECK(WaitCalls == 1);
    State.MirrorCurrent = FALSE;
    WaitHook = AskHeld;
    ReadScreen(SCREEN_DC);
    HOST_CHECK(WaitCalls == 2 && State.MirrorCurrent);
    HOST_CHECK_MSG(FillScreenRead(1, 0) == 0 && !State.MirrorCurrent, "a changed frame without readers keeps the mirror current");

    ResetScreen();
    WaitHook = MirrorTurnedOff;
    ReadScreen(SCREEN_DC);
    HOST_CHECK(WaitCalls == 1);
    ResetScreen();
    WaitHook = DetachScreenReads;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(WaitCalls == 1 && !State.ScreenMirror, "the compositor's exit leaves the screen read waiting");

    ResetScreen();
    Allocations = HostPoolAllocations - HostPoolFrees;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(WaitCalls == 1 && IsListEmpty(&State.ScreenReads), "a read left early stays queued");
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);
}

static VOID SetAffinity(DWORD Affinity)
{
    W32kEnterUserExclusive();
    Window.DisplayAffinity = Affinity;
    W32kCaptureChanged(&Window);
    W32kLeaveUser();
}

static VOID ResetProtected(VOID)
{
    ResetScreen();
    State.Damaged = FALSE;
    State.MirrorFlags = DWM_MIRROR_POSSIBLE | DWM_MIRROR_NEEDED;
    State.LeavesOut = FALSE;
    State.CaptureStamp = 1;
    State.CopyStamp = 0;
    Other.WindowRect.left = 10;
    Other.WindowRect.right = 20;
    Other.DisplayAffinity = WDA_NONE;
    InitializeListHead(&DesktopWindow.Children);
    InsertTailList(&DesktopWindow.Children, &Window.SiblingLink);
    InsertTailList(&DesktopWindow.Children, &Other.SiblingLink);
    OwnerThread.Process = &OtherW32Process;
    Window.Thread = &OwnerThread;
    RegionFails = FALSE;
    CopyDrops = 0;
    WindowDamages = 0;
}

static BOOLEAN HidesWindow(VOID)
{
    return Hidden.Count == 1 && RtlEqualMemory(&Hidden.Extents, &Window.WindowRect, sizeof(RECT));
}

static BOOLEAN HidesAll(VOID)
{
    return Hidden.Count == 1 && Hidden.Extents.left == 0 && Hidden.Extents.top == 0 &&
           Hidden.Extents.right == MAXLONG && Hidden.Extents.bottom == MAXLONG;
}

static VOID TestProtected(VOID)
{
    W32K_REDIRECTION Redirection;

    ResetProtected();
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(Hidden.Count == 0, "a screen without protected windows hides something");
    Window.DisplayAffinity = WDA_MONITOR;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "a screen read sees a window that is for the monitor only");
    Window.DisplayAffinity = WDA_EXCLUDEFROMCAPTURE;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "a screen read sees an excluded window the copy still holds");
    Other.DisplayAffinity = WDA_MONITOR;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(Hidden.Count == 2, "only one of two protected windows is hidden");
    RegionFails = TRUE;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesAll(), "a region that cannot be built leaves a protected window readable");
    RegionFails = FALSE;
    Other.DisplayAffinity = WDA_NONE;
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(Hidden.Count == 0, "the compositor does not see a protected window");
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    PreviousMode = KernelMode;
    ReadScreen(SCREEN_DC);
    PreviousMode = UserMode;
    HOST_CHECK(Hidden.Count == 0);

    ReadScreen(WINDOW_DC);
    HOST_CHECK_MSG(HidesAll(), "another process reads a protected window through its DC");
    OwnerThread.Process = &AppW32Process;
    ReadScreen(WINDOW_DC);
    HOST_CHECK_MSG(Hidden.Count == 0, "a process cannot read its own protected window");
    OwnerThread.Process = &OtherW32Process;
    Window.DisplayAffinity = WDA_NONE;
    ReadScreen(WINDOW_DC);
    HOST_CHECK(Hidden.Count == 0);

    ResetProtected();
    RtlZeroMemory(&Redirection, sizeof(Redirection));
    Window.Redirection = &Redirection;
    SetAffinity(WDA_EXCLUDEFROMCAPTURE);
    HOST_CHECK_MSG(DroppedPicture == &Window, "a new affinity keeps the window's picture");
    HOST_CHECK_MSG(State.CaptureStamp == 2 && !State.MirrorCurrent, "a new affinity leaves the old copy current");
    HOST_CHECK_MSG(WindowDamages == 1 && LastDamage.left == Window.WindowRect.left &&
                   LastDamage.bottom == Window.WindowRect.bottom, "a new affinity does not compose the window again");
    FrameLeavesOut(TRUE);
    HOST_CHECK(State.LeavesOut && State.ScreenMirror && CopyDrops == 0);
    State.MirrorCurrent = TRUE;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "an excluded window is readable before the copy leaves it out");
    W32kScreenCopyStored(0, 1);
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "an old copy counts as one without the window");
    W32kScreenCopyStored(0, 2);
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(Hidden.Count == 0, "a window the copy leaves out reads as a hole");
    Window.DisplayAffinity = WDA_MONITOR;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "the copy counts as one without a window that is for the monitor only");
    State.CaptureStamp = MAXULONG;
    SetAffinity(WDA_NONE);
    HOST_CHECK_MSG(State.CaptureStamp == 1, "the stamp of a copy that leaves nothing out is given to a window");
    FrameLeavesOut(FALSE);
    HOST_CHECK_MSG(CopyDrops == 1 && !State.LeavesOut && State.CopyStamp == 0, "the driver keeps the copy");
    FrameLeavesOut(FALSE);
    HOST_CHECK_MSG(CopyDrops == 1, "a copy that is gone is dropped again");

    ResetProtected();
    State.MirrorFlags = DWM_MIRROR_POSSIBLE;
    FrameLeavesOut(FALSE);
    HOST_CHECK_MSG(!State.ScreenMirror, "a display that captures itself reads the compositor's copy");
    FrameLeavesOut(TRUE);
    HOST_CHECK_MSG(State.ScreenMirror, "a display that captures itself shows the excluded window");
    State.MirrorFlags = 0;
    FrameLeavesOut(TRUE);
    HOST_CHECK_MSG(!State.LeavesOut && !State.ScreenMirror, "a compositor that cannot copy is asked for one");
    Window.Redirection = NULL;
    Window.Thread = NULL;
}

int main(void)
{
    InitializeListHead(&State.ScreenReads);
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    Window.Header.Handle = (HANDLE)0x1002;
    InitializeListHead(&DesktopWindow.Children);
    TestProtected();
    InitializeListHead(&DesktopWindow.Children);
    TestScreenReads();
    TestRepeatedReports();
    return HOST_CHECK_DONE();
}
