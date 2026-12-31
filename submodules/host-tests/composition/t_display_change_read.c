/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program that reads the screen after a display change gets a picture made after the change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "display_change.h"

#define HOLD 1000

static KEVENT ReadEvent;
static union { DWM_FRAME_HEADER Header; UCHAR Space[DWM_FRAME_BYTES]; } Frame;
static ULONG Served, Waits, ChangeAtWait, Changes, StoredChange;
static BOOL Stored, Hold, NoCopy;
static UCHAR Caller;
static SURFACE OldScreen, NewScreen, Redirected;
static SERVERINFO ServerInfo;
static SYSTEM_CURSORINFO Cursor;

PSERVERINFO gpsi = &ServerInfo;
SPIVALUES gspv;
PUSER_MESSAGE_QUEUE gpqForeground;
ATOM AtomDwmCompositionHold = 1, AtomDwmShellHold, AtomDwmCloseTransitionProgress, AtomDwmGlassClip;

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
VOID FASTCALL UserEnterExclusive(VOID) { HOST_CHECK(!Entered); Entered = TRUE; }
VOID FASTCALL UserLeave(VOID) { HOST_CHECK(Entered); Entered = FALSE; }
PWND FASTCALL UserGetDesktopWindow(VOID) { return &Desktop; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
PSYSTEM_CURSORINFO IntGetSysCursorInfo(VOID) { return &Cursor; }
ULONGLONG NTAPI EngGetTickCount(VOID) { return HOLD; }
BOOLEAN IntDCompositionHasPending(VOID) { return FALSE; }
PSIZEL FASTCALL PDEVOBJ_sizl(PPDEVOBJ ppdev, PSIZEL psizl) { psizl->cx = CX; psizl->cy = CY; return psizl; }

HANDLE FASTCALL UserGetProp(PWND Wnd, ATOM Atom, BOOLEAN SystemProp)
{
    return Hold && Atom == AtomDwmCompositionHold ? (HANDLE)HOLD : NULL;
}

static ULONG Pull(ULONG Report)
{
    RtlZeroMemory(&Frame.Header, sizeof(Frame.Header));
    Frame.Header.Magic = DWM_FRAME_MAGIC;
    Frame.Header.BufBytes = sizeof(Frame);
    Frame.Header.ScreenMirror = 1;
    Frame.Header.ScreenReadServed = Report;
    HOST_CHECK(IntCompositionDwmGetFrame(&Frame) == STATUS_SUCCESS);
    HOST_CHECK((Frame.Header.Held != 0) == Hold);
    return Frame.Header.ScreenReadRequest;
}

static VOID Change(VOID)
{
    IntCompositionOnDisplayChangeBegin();
    Stored = FALSE;
    Changes++;
    IntCompositionOnDisplayChangeEnd(TRUE);
}

/* dwm copies the desktop for the request of a frame, and reports the request with the next one even without a copy */
static VOID Compose(ULONG Request, BOOL ChangeNow)
{
    if (Request != 0 && !NoCopy)
    {
        Stored = TRUE;
        StoredChange = Changes;
    }
    if (ChangeNow)
        Change();
    if (Request != 0 && !NoCopy)
        IntCompositionScreenReadServed(Request);
    if (Request != 0)
        Served = Request;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PEPROCESS Reader;
    BOOL WasEntered;

    HOST_CHECK(Object == &ReadEvent);
    if (++Waits > 8)
        HostFail("the reader waits for ever");
    WasEntered = Entered;
    Entered = TRUE;
    Reader = g_DwmProcess;
    g_DwmProcess = PsGetCurrentProcess();
    Compose(Pull(Served), Waits == ChangeAtWait);
    Pull(Served);
    g_DwmProcess = Reader;
    Entered = WasEntered;
    return STATUS_SUCCESS;
}

static VOID Read(const char *When, BOOL NewCopy)
{
    LONG Before = g_ScreenReadRequest;

    Waits = 0;
    IntCompositionPrepareScreenReadUnlocked(0);
    HOST_CHECK_MSG(NoCopy || (Stored && StoredChange == Changes), "%s: the copy is from before the change", When);
    HOST_CHECK_MSG((g_ScreenReadRequest != Before) == NewCopy, "%s: asked for %d new copies", When,
                   (int)(g_ScreenReadRequest - Before));
    HOST_CHECK_MSG(g_ScreenReadServed == g_ScreenReadRequest, "%s: a read stays open", When);
    ChangeAtWait = 0;
}

static VOID Start(VOID)
{
    Open(FALSE);
    g_DwmProcess = PsGetCurrentProcess();
    g_ScreenReadEvent = &ReadEvent;
    g_DwmScreenMirror = TRUE;
    g_ScreenCopy.Current = FALSE;
    Pull(Served);
    Read("first read", TRUE);
    Pull(Served);
    Read("nothing changed", FALSE);
}

/* dwm drops the first frame of a new size and reports its last copy again */
static VOID ReportedAgain(VOID)
{
    LONG Last;

    Start();
    Last = g_ScreenReadServed;
    Change();
    HOST_CHECK(Pull(Served) == 0);
    HOST_CHECK(Frame.Header.Dirty != 0);
    HOST_CHECK(Pull(Served) == 0);
    HOST_CHECK(Frame.Header.Dirty == 0);
    HOST_CHECK(g_ScreenReadServed == Last);
    Read("after the change", TRUE);
    Read("after the new copy", FALSE);
}

static VOID ReportedInHold(VOID)
{
    Start();
    Change();
    Pull(Served);
    Hold = TRUE;
    Pull(Served);
    Hold = FALSE;
    Read("after a hold", TRUE);
}

static VOID ChangedWhileWaiting(VOID)
{
    Start();
    Change();
    ChangeAtWait = 1;
    Read("changed while the program waits", TRUE);
}

static VOID ReportedWithoutCopy(VOID)
{
    Start();
    Change();
    Pull(Served);
    NoCopy = TRUE;
    Read("dwm has no copy", TRUE);
    NoCopy = FALSE;
    Read("after a request without a copy", TRUE);
    Read("after its copy", FALSE);
}

/* dwm is a user program: win32k takes no answer to a request that it did not send, or that is answered already */
static VOID ReportedWrongNumber(VOID)
{
    static const ULONG Offsets[] = {1, 100, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFF00, 0xFFFFFFFF, 0};
    ULONG Index, Direct;
    LONG Last;

    for (Direct = 0; Direct < 2; Direct++)
    {
        for (Index = 0; Index < ARRAYSIZE(Offsets); Index++)
        {
            Start();
            Last = g_ScreenReadServed;
            HOST_CHECK(Last == g_ScreenReadRequest);
            if (Direct)
                IntCompositionScreenReadServed(Last + Offsets[Index]);
            else
                Pull(Last + Offsets[Index]);
            HOST_CHECK_MSG(g_ScreenReadServed == Last, "report %#x: win32k took it", Offsets[Index]);
            Change();
            if (Direct)
                IntCompositionScreenReadServed(Last + Offsets[Index]);
            else
                Pull(Last + Offsets[Index]);
            HOST_CHECK_MSG(g_ScreenReadServed == Last, "report %#x after a change: win32k took it", Offsets[Index]);
            Read("after a wrong number", TRUE);
        }
    }
}

static VOID NumbersWrap(VOID)
{
    static const ULONG Numbers[] = {0x7FFFFFFD, 0xFFFFFFFD};
    ULONG Index, Count;

    for (Index = 0; Index < ARRAYSIZE(Numbers); Index++)
    {
        g_ScreenReadRequest = g_ScreenReadServed = g_ScreenReadDiscarded = Numbers[Index];
        Served = 0;
        for (Count = 0; Count < 3; Count++)
        {
            Start();
            Change();
            Pull(Served);
            Read("near the wrap", TRUE);
        }
    }

    Start();
    for (Count = 0; Count < 5; Count++)
    {
        g_ScreenReadRequest += 0x3FFFFFFF;
        g_ScreenReadServed = g_ScreenReadRequest;
        Pull(0);
        Read("long after the last change", FALSE);
    }
}

/* A DC keeps the surface from before the change until it is drawn with or read */
static VOID ReadDc(const char *When, DCTYPE Type, ULONG Flags, PSURFACE Surface, BOOL Snap, BOOL NewCopy)
{
    LONG Before;

    Start();
    Change();
    Pull(Served);
    Before = g_ScreenReadRequest;
    Waits = 0;
    Display.pSurface = &NewScreen;
    Screen.dctype = Type;
    Screen.fs = Flags;
    Screen.dclevel.pSurface = Surface;
    g_DwmProcess = (PEPROCESS)&Caller;
    Entered = Snap;
    if (Snap)
        IntCompositionPrepareScreenReadFromSnap(ScreenDeviceContext);
    else
        IntCompositionPrepareScreenRead(ScreenDeviceContext);
    HOST_CHECK_MSG(Entered == Snap, "%s, snap %d: the lock is wrong", When, Snap);
    Entered = TRUE;
    g_DwmProcess = PsGetCurrentProcess();
    HOST_CHECK_MSG((g_ScreenReadRequest != Before) == NewCopy, "%s, snap %d: asked for %d new copies", When, Snap,
                   (int)(g_ScreenReadRequest - Before));
    HOST_CHECK_MSG(!NewCopy || (Stored && StoredChange == Changes), "%s, snap %d: no copy from after the change", When, Snap);
    HOST_CHECK_MSG(g_ScreenReadServed == g_ScreenReadRequest, "%s, snap %d: a read stays open", When, Snap);
    HOST_CHECK(Screen.dclevel.pSurface == Surface);
}

static VOID ReadThroughDc(VOID)
{
    BOOL Snap;

    for (Snap = FALSE; Snap <= TRUE; Snap++)
    {
        ReadDc("a screen DC", DCTYPE_DIRECT, 0, &NewScreen, Snap, TRUE);
        ReadDc("a screen DC from before the change", DCTYPE_DIRECT, 0, &OldScreen, Snap, TRUE);
        ReadDc("a redirected window DC", DCTYPE_DIRECT, DC_REDIRECTION, &Redirected, Snap, FALSE);
        ReadDc("a memory DC", DCTYPE_MEMORY, 0, &Redirected, Snap, FALSE);
        ReadDc("a DC without a surface", DCTYPE_DIRECT, 0, NULL, Snap, FALSE);
    }
}

int main(void)
{
    ReadThroughDc();
    ReportedAgain();
    ReportedInHold();
    ChangedWhileWaiting();
    ReportedWithoutCopy();
    ReportedWrongNumber();
    NumbersWrap();
    return HOST_CHECK_DONE();
}
