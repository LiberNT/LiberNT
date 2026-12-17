/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The area of a window frame is clipped to the window, a frame is never refused for it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

static WND Window, DesktopWindow;
static THREADINFO Thread;
static PROCESSINFO Process;
static SURFACE Surface;
static PDEVOBJ Device;
static DC Screen;
static LFONT Font;
static LONG Locked;
static ULONG DriverRects;
static RECT DriverRect;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext = (HDC)&Screen;
HDC hSystemBM;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
BOOL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd == (HWND)&Window ? &Window : NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &DesktopWindow; }

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(Locked++ == 0); }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(--Locked == 0); }
VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { HOST_CHECK(ppdev == &Device && --ppdev->cPdevRefs == 1); }

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { HOST_CHECK(Object == &Screen.BaseObject); }

PGDIOBJ NTAPI
GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type)
{
    return Object == (HGDIOBJ)&Screen ? &Screen.BaseObject : NULL;
}

BOOLEAN NTAPI
DxgkEngAddRedirBitmapD3DDirtyRgn(ULONG_PTR SurfaceHandle, const RECT *DirtyRects, UINT DirtyRectCount, const HANDLE *Contexts,
                                 UINT ContextCount)
{
    HOST_CHECK(SurfaceHandle == (ULONG_PTR)&Surface && DirtyRectCount == 1);
    DriverRect = DirtyRects[0];
    DriverRects++;
    return TRUE;
}

static NTSTATUS
Update(ULONGLONG Id, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    DWM_DX_SURFACE_EXCHANGE Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Action = DWM_DX_SURFACE_UPDATE_GDI;
    Request.Window = (ULONG_PTR)&Window;
    Request.UpdateId = Id;
    RECTL_vSetRect(&Request.UpdateRect, Left, Top, Right, Bottom);
    return IntCompositionDwmDxSurface(&Request);
}

static VOID
Check(PCSTR Case, LONG Left, LONG Top, LONG Right, LONG Bottom, BOOLEAN Drawn, RECT Expected, BOOLEAN WholeClient)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];
    ULONGLONG Id = 0;
    NTSTATUS Status;

    Entry->Redirect.BackDirtyValid = FALSE;
    Entry->Redirect.GdiConsumedUpdateId = Entry->Redirect.GdiIssuedUpdateId;
    Entry->BackComplete = Entry->BackingDrawn = FALSE;
    Entry->Damaged = FALSE;
    DriverRects = 0;
    Status = IntCompositionIssueGdiUpdate(Entry, &Window, FALSE, &Id);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Id != 0, "%s: no frame, %x", Case, Status);
    Status = Update(Id, Left, Top, Right, Bottom);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: %x", Case, Status);
    HOST_CHECK_MSG(Entry->Redirect.GdiPublishedUpdateId == Id, "%s: the frame is not sent", Case);
    HOST_CHECK_MSG(DriverRects == Drawn, "%s: the driver gets %u areas", Case, DriverRects);
    HOST_CHECK_MSG(!!Entry->Redirect.BackDirtyValid == Drawn, "%s: damage %d", Case, Entry->Redirect.BackDirtyValid);
    HOST_CHECK_MSG(Entry->Damaged == Drawn, "%s: the window is damaged %d", Case, Entry->Damaged);
    HOST_CHECK_MSG(!!Entry->BackingDrawn == Drawn, "%s: drawn %d", Case, Entry->BackingDrawn);
    HOST_CHECK_MSG(!!Entry->BackComplete == WholeClient, "%s: complete %d", Case, Entry->BackComplete);
    if (Drawn)
    {
        HOST_CHECK_MSG(RtlEqualMemory(&DriverRect, &Expected, sizeof(RECT)), "%s: the driver gets %d,%d %d,%d", Case, DriverRect.left,
                       DriverRect.top, DriverRect.right, DriverRect.bottom);
        HOST_CHECK_MSG(RtlEqualMemory(&Entry->Redirect.BackDirtyRect, &Expected, sizeof(RECT)), "%s: wrong damage", Case);
    }
    Status = Update(Id, Left, Top, Right, Bottom);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "%s: sent twice: %x", Case, Status);
}

int main(void)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];
    const RECT None = { 0, 0, 0, 0 }, Whole = { 0, 0, 320, 240 };

    Process.peProcess = PsGetCurrentProcess();
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &DesktopWindow;
    RECTL_vSetRect(&Window.rcWindow, 40, 40, 360, 280);
    RECTL_vSetRect(&Window.rcClient, 48, 71, 352, 272);
    Screen.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_DC_TYPE;
    Font.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_FONT_TYPE;
    Screen.dclevel.plfnt = &Font;
    Device.cPdevRefs = 1;
    Screen.ppdev = &Device;
    gbCompositionEnabled = TRUE;
    g_DwmAttached = TRUE;
    Entry->Wnd = g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;
    Entry->Redirect.psurf = &Surface;
    Entry->Redirect.hbmp = (HBITMAP)&Surface;
    Entry->Redirect.cx = 320;
    Entry->Redirect.cy = 240;
    RECTL_vSetRect(&Entry->Redirect.rcClient, 8, 31, 312, 232);
    Entry->Redirect.BackGlobalShare = 77;

    /* Windows 11 returns S_OK for each of these */
    Check("the client area in the window", 8, 31, 312, 232, TRUE, (RECT){ 8, 31, 312, 232 }, TRUE);
    Check("the client size at 0,0", 0, 0, 304, 201, TRUE, (RECT){ 0, 0, 304, 201 }, FALSE);
    Check("the whole window", 0, 0, 320, 240, TRUE, Whole, TRUE);
    Check("one past the window", 0, 0, 321, 241, TRUE, Whole, TRUE);
    Check("the largest area", MINLONG, MINLONG, MAXLONG, MAXLONG, TRUE, Whole, TRUE);
    Check("from -1", -1, -1, 100, 100, TRUE, (RECT){ 0, 0, 100, 100 }, FALSE);
    Check("the title bar", 0, 0, 320, 10, TRUE, (RECT){ 0, 0, 320, 10 }, FALSE);
    Check("right of the window", 4000, 4000, 4100, 4100, FALSE, None, FALSE);
    Check("left of the window", -200, -200, -100, -100, FALSE, None, FALSE);
    Check("an empty area", 10, 10, 10, 10, FALSE, None, FALSE);
    Check("no area", 0, 0, 0, 0, FALSE, None, FALSE);
    Check("an inverted area", 100, 100, 50, 50, FALSE, None, FALSE);
    HOST_CHECK(Locked == 0 && Device.cPdevRefs == 1);
    return HOST_CHECK_DONE();
}
