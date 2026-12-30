/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A screen read leaves out protected windows, also through a DC from before a display change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/window.c"
#include <hostrt.h>

static SURFACE OldScreen, NewScreen, Redirected;
static PDEVOBJ Display;
static LFONT Font;
static DC Dc;
static WND Desktop, Window;
static REGION Visible;
static ULONG Shared;

ATOM AtomDisplayAffinity;

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
BOOL FASTCALL UserIsEntered(VOID) { return Shared != 0; }
VOID FASTCALL UserEnterShared(VOID) { Shared++; }
VOID FASTCALL UserLeave(VOID) { Shared--; }
BOOL FASTCALL IntCompositionIsAttachedProcess(VOID) { return FALSE; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
HWND FASTCALL IntWindowFromDC(HDC hDc) { return NULL; }
PVOID FASTCALL UserGetProp(PWND Wnd, ATOM Atom, BOOLEAN SystemProp) { return Wnd == &Window ? (PVOID)WDA_MONITOR : NULL; }
PREGION FASTCALL VIS_ComputeVisibleRegion(PWND Wnd, BOOLEAN ClientArea, BOOLEAN ClipChildren, BOOLEAN ClipSiblings)
{
    HOST_CHECK(Wnd == &Window);
    return &Visible;
}

static VOID Read(const char *Name, DCTYPE Type, ULONG Flags, PSURFACE Surface, PREGION Expected)
{
    PREGION Region;

    Dc.dctype = Type;
    Dc.fs = Flags;
    Dc.dclevel.pSurface = Surface;
    Region = UserCaptureAffinityRegion((HDC)&Dc, FALSE);
    HOST_CHECK_MSG(Region == Expected, "%s: the protected window is %s", Name, Region != NULL ? "left out" : "read");
    HOST_CHECK(Shared == 0);
}

int main(void)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Dc.dclevel.plfnt = &Font;
    Dc.ppdev = &Display;
    Display.pSurface = &NewScreen;
    Desktop.spwndChild = &Window;

    Read("a screen DC", DCTYPE_DIRECT, 0, &NewScreen, &Visible);
    Read("a screen DC from before the change", DCTYPE_DIRECT, 0, &OldScreen, &Visible);
    Read("a redirected window DC", DCTYPE_DIRECT, DC_REDIRECTION, &Redirected, NULL);
    Read("a memory DC", DCTYPE_MEMORY, 0, &Redirected, NULL);
    Read("a DC without a surface", DCTYPE_DIRECT, 0, NULL, NULL);
    return HOST_CHECK_DONE();
}
