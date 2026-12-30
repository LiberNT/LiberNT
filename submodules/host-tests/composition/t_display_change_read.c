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
static SERVERINFO ServerInfo;
static SYSTEM_CURSORINFO Cursor;

PSERVERINFO gpsi = &ServerInfo;
SPIVALUES gspv;
PUSER_MESSAGE_QUEUE gpqForeground;
ATOM AtomDwmCompositionHold = 1, AtomDwmShellHold, AtomDwmCloseTransitionProgress, AtomDwmGlassClip;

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
    HOST_CHECK(Object == &ReadEvent);
    if (++Waits > 8)
        HostFail("the reader waits for ever");
    Compose(Pull(Served), Waits == ChangeAtWait);
    Pull(Served);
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

int main(void)
{
    ReportedAgain();
    ReportedInHold();
    ChangedWhileWaiting();
    ReportedWithoutCopy();
    return HOST_CHECK_DONE();
}
