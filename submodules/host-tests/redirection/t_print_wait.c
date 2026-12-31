/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PrintWindow looks at the window again after it waited for the compositor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include <win32k.h>

#define co_UserRedrawWindow HostRedrawWindow
#include "subsystems/win/win32k/user/ntuser/painting.c"
#include <hostrt.h>

typedef enum _DURING_WAIT { WAIT_ONLY, WAIT_PROTECTED, WAIT_CLOSED } DURING_WAIT;

static WND Window;
static THREADINFO Thread;
static PROCESSINFO Owner, Caller;
static DWORD Affinity;
static HWND DcWindow;
static DURING_WAIT DuringWait;
static BOOL Bare;
static int ReleasedDcs, GdiCopies, SavedStates;

#define WINDOW_DC ((HDC)(ULONG_PTR)0x100)
#define MEMORY_DC ((HDC)(ULONG_PTR)0x200)
#define TARGET_DC ((HDC)(ULONG_PTR)0x300)

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Caller; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PWND FASTCALL UserGetAncestor(PWND Wnd, UINT Type) { return Wnd; }
BOOL FASTCALL IntIsWindowVisible(PWND Wnd) { return TRUE; }
BOOL FASTCALL IntIsUpdateLayeredWindow(PWND Wnd) { return FALSE; }
PWND FASTCALL IntLayeredGetAside(PWND Wnd) { return NULL; }
BOOL FASTCALL IntCompositionIsEnabled(VOID) { return TRUE; }
BOOL IntCompositionHasNoRedirectionBitmap(PWND Wnd) { return Bare; }
DWORD FASTCALL IntGetWindowDisplayAffinity(PWND Wnd) { return Affinity; }
HWND FASTCALL IntWindowFromDCEx(HDC Dc, ULONG Flags) { return Dc == WINDOW_DC ? DcWindow : NULL; }
HDC NTAPI NtGdiCreateCompatibleDC(HDC Dc) { return MEMORY_DC; }
HBITMAP APIENTRY NtGdiCreateCompatibleBitmap(HDC Dc, INT Width, INT Height) { return (HBITMAP)(ULONG_PTR)0x400; }
HBITMAP APIENTRY NtGdiSelectBitmap(HDC Dc, HBITMAP Bitmap) { return (HBITMAP)(ULONG_PTR)0x500; }
BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { return TRUE; }
BOOL FASTCALL IntGdiDeleteDC(HDC Dc, BOOL Force) { return TRUE; }
BOOL FASTCALL IntGdiCleanDC(HDC Dc) { return TRUE; }
BOOL APIENTRY NtGdiRestoreDC(HDC Dc, INT Level) { return Level == -1 && SavedStates-- > 0; }
INT APIENTRY NtGdiSaveDC(HDC Dc) { return ++SavedStates; }
BOOL APIENTRY NtGdiPatBlt(HDC Dc, INT x, INT y, INT Width, INT Height, DWORD Rop) { return TRUE; }

HDC FASTCALL UserGetDCEx(PWND Wnd, HANDLE Region, ULONG Flags)
{
    DcWindow = UserHMGetHandle(Wnd);
    return WINDOW_DC;
}

INT FASTCALL UserReleaseDC(PWND Wnd, HDC Dc, BOOL EndPaint)
{
    HOST_CHECK_MSG(DcWindow == UserHMGetHandle(Wnd), "a DC that belongs to %p is released for %p", DcWindow,
                   UserHMGetHandle(Wnd));
    ++ReleasedDcs;
    return 1;
}

BOOL FASTCALL IntGdiCopyWindowContent(HDC Dest, INT Width, INT Height, HDC Source, INT x, INT y)
{
    if (DuringWait == WAIT_PROTECTED)
        Affinity = WDA_MONITOR;
    else if (DuringWait == WAIT_CLOSED)
        DcWindow = (HWND)(ULONG_PTR)0x777;
    return FALSE;
}

BOOL APIENTRY NtGdiBitBlt(HDC Dest, INT xDest, INT yDest, INT Width, INT Height, HDC Source, INT x, INT y, DWORD Rop,
                          DWORD Background, FLONG Flags)
{
    if (Source == WINDOW_DC)
        ++GdiCopies;
    return TRUE;
}

static void Print(const char *Name, DURING_WAIT During, BOOL NoBitmap, BOOL Result, int Copies, int Released)
{
    BOOL Printed;

    Affinity = WDA_NONE;
    DuringWait = During;
    Bare = NoBitmap;
    ReleasedDcs = GdiCopies = 0;
    Printed = co_IntPrintWindow(&Window, TARGET_DC, PW_RENDERFULLCONTENT);
    HOST_CHECK_MSG(Printed == Result, "%s: PrintWindow gives %d", Name, Printed);
    HOST_CHECK_MSG(GdiCopies == Copies, "%s: %d copies from the window DC", Name, GdiCopies);
    HOST_CHECK_MSG(SavedStates == 0, "%s: %d saved states are left", Name, SavedStates);
    HOST_CHECK_MSG(ReleasedDcs == Released, "%s: %d DCs released", Name, ReleasedDcs);
}

int main(void)
{
    Window.head.h = (HANDLE)&Window;
    Window.head.cLockObj = 1;
    Window.head.pti = &Thread;
    Thread.ppi = &Owner;
    RECTL_vSetRect(&Window.rcWindow, 0, 0, 320, 240);
    RECTL_vSetRect(&Window.rcClient, 8, 31, 312, 232);

    for (int NoBitmap = FALSE; NoBitmap <= TRUE; ++NoBitmap)
    {
        Print("no answer", WAIT_ONLY, NoBitmap, TRUE, !NoBitmap, 1);
        Print("protected while waiting", WAIT_PROTECTED, NoBitmap, TRUE, 0, 1);
        Print("closed while waiting", WAIT_CLOSED, NoBitmap, FALSE, 0, 0);
    }
    return HOST_CHECK_DONE();
}
