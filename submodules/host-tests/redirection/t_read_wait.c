/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A read of a window's own pixels waits for a compositor that is still drawing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include <win32k.h>

#define SECOND 10000000ULL

static ULONGLONG Clock100ns;
static UCHAR Caller, Compositor;

#define KeQueryInterruptTime() Clock100ns
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define PsGetCurrentProcess() ((PEPROCESS)&Caller)

#include "subsystems/win/win32k/user/ntuser/composition.c"
#include <hostrt.h>

static WND Window, DesktopWindow;
static THREADINFO Thread;
static PROCESSINFO Process;
static DC WindowDc;
static LFONT Font;
static PDEVOBJ Device;
static SURFACE Screen, Redirected, Picture;
static ULONGLONG AnswerAt;
static BOOL Entered, ProtectWhileWaiting;
static DWORD Affinity;
static LONG PictureLocks, RedirectedReferences;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext;
HDC hSystemBM;
ATOM AtomDwmNcRenderingPolicy;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
BOOL FASTCALL UserIsEntered(VOID) { return Entered; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return Entered; }
BOOL FASTCALL UserIsEnteredShared(VOID) { return FALSE; }
VOID FASTCALL UserEnterExclusive(VOID) { HOST_CHECK(!Entered); Entered = TRUE; }
VOID FASTCALL UserLeave(VOID) { HOST_CHECK(Entered); Entered = FALSE; }
PWND FASTCALL UserGetDesktopWindow(VOID) { return NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &DesktopWindow; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &Window; }
HWND FASTCALL IntWindowFromDCEx(HDC hDc, ULONG Flags) { return UserHMGetHandle(&Window); }
BOOL FASTCALL IntIsWindowVisible(PWND Wnd) { return TRUE; }
DWORD FASTCALL IntGetWindowDisplayAffinity(PWND Wnd) { return Affinity; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
HBITMAP NTAPI GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap,
                                ULONG cjSizeImage, PVOID pvBits, FLONG flags) { return (HBITMAP)&Picture; }
BOOL APIENTRY EngDeleteSurface(HSURF hsurf) { return TRUE; }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD ObjectType) { ++PictureLocks; return hobj; }
VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ pobj) { ++RedirectedReferences; }

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj)
{
    if ((PVOID)pobj == &Picture)
        --PictureLocks;
    else
        --RedirectedReferences;
}

VOID NTAPI KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN State) { Event->Header.SignalState = State; }
LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { Event->Header.SignalState = 1; return 0; }

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    ULONGLONG End = Clock100ns + (ULONGLONG)-Timeout->QuadPart;

    HOST_CHECK(!Entered && Timeout->QuadPart < 0);
    if (AnswerAt > End)
    {
        Clock100ns = End;
        return STATUS_TIMEOUT;
    }
    Clock100ns = AnswerAt;
    if (ProtectWhileWaiting)
        Affinity = WDA_MONITOR;
    UserEnterExclusive();
    IntCompositionFramePresented();
    IntCompositionFrameIssued(TRUE);
    IntCompositionCompleteChrome(CONTAINING_RECORD(g_ChromeReads.Flink, DWM_CHROME_READ, Link), TRUE);
    UserLeave();
    return STATUS_SUCCESS;
}

/* The compositor answers when it fetches its next frame, which it does once the one it draws is done */
static void Read(const char *Name, BOOL Drawing, ULONGLONG Answer, BOOL Answered, ULONGLONG End)
{
    PSURFACE Backing = NULL, Result;

    Clock100ns = 0;
    Affinity = WDA_NONE;
    AnswerAt = Answer;
    g_DwmFramePresented = 9;
    g_DwmFrameIssued = Drawing ? 10 : 9;
    PictureLocks = RedirectedReferences = 0;
    Result = IntCompositionReadChrome((HDC)&WindowDc, NULL, &Backing);
    HOST_CHECK_MSG(Result == (Answered ? &Picture : NULL), "%s: the read gives %p", Name, Result);
    HOST_CHECK_MSG(Backing == (Answered ? &Redirected : NULL), "%s: the backing is %p", Name, Backing);
    HOST_CHECK_MSG(Clock100ns == End, "%s: the read ended at %llu, not %llu", Name, Clock100ns, End);
    HOST_CHECK_MSG(PictureLocks == Answered && RedirectedReferences == Answered, "%s: %d picture locks, %d references", Name,
                   PictureLocks, RedirectedReferences);
    HOST_CHECK_MSG(IsListEmpty(&g_ChromeReads) && !Entered, "%s: the request or the lock is left behind", Name);
}

int main(void)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];

    g_DwmAttached = TRUE;
    g_DwmProcess = (PEPROCESS)&Compositor;
    WindowDc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    WindowDc.dctype = DCTYPE_DIRECT;
    WindowDc.ppdev = &Device;
    WindowDc.dclevel.plfnt = &Font;
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    WindowDc.dclevel.pSurface = &Redirected;
    Device.pSurface = &Screen;
    Window.head.h = (HANDLE)&Window;
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &DesktopWindow;
    Window.style = WS_CAPTION | WS_VISIBLE;
    RECTL_vSetRect(&Window.rcWindow, 0, 0, 320, 240);
    RECTL_vSetRect(&Window.rcClient, 8, 31, 312, 232);
    Entry->Wnd = g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;
    Entry->Redirect.psurf = &Redirected;
    Entry->Redirect.cx = 320;
    Entry->Redirect.cy = 240;

    Read("prompt answer", FALSE, SECOND, TRUE, SECOND);
    Read("slow frame", TRUE, 12 * SECOND, TRUE, 12 * SECOND);
    Read("no frame fetched", FALSE, MAXULONGLONG, FALSE, 5 * SECOND);
    Read("frame that never ends", TRUE, MAXULONGLONG, FALSE, 30 * SECOND);
    ProtectWhileWaiting = TRUE;
    Read("protected before the answer", FALSE, SECOND, FALSE, SECOND);
    return HOST_CHECK_DONE();
}
