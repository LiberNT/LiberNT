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
static PVOID Current = &Caller;

#define KeQueryInterruptTime() Clock100ns
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define PsGetCurrentProcess() ((PEPROCESS)Current)

#include "subsystems/win/win32k/user/ntuser/composition.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

static WND Window, Child, DesktopWindow;
static THREADINFO Thread;
static PROCESSINFO Process;
static DC WindowDc;
static LFONT Font;
static PDEVOBJ Device;
static SURFACE Screen, Redirected, Picture;
static ULONGLONG AnswerAt;
static BOOL Entered, ProtectWhileWaiting;
static DWORD Affinity;
static LONG PictureLocks, RedirectedReferences, Waits;
static ULONG Drawn[320 * 240], PicturePixels[340 * 240];

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext;
HDC hSystemBM;
ATOM AtomDwmNcRenderingPolicy;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
KPROCESSOR_MODE NTAPI (ExGetPreviousMode)(VOID) { return UserMode; }
BOOL FASTCALL UserIsEntered(VOID) { return Entered; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return Entered; }
BOOL FASTCALL UserIsEnteredShared(VOID) { return FALSE; }
VOID FASTCALL UserEnterExclusive(VOID) { HOST_CHECK(!Entered); Entered = TRUE; }
VOID FASTCALL UserLeave(VOID) { HOST_CHECK(Entered); Entered = FALSE; }
PWND FASTCALL UserGetDesktopWindow(VOID) { return NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &DesktopWindow; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &Window; }
PWND FASTCALL ValidateHwndNoErr(HWND hWnd) { return &Window; }
HWND FASTCALL IntWindowFromDCEx(HDC hDc, ULONG Flags) { return UserHMGetHandle(&Window); }
BOOL FASTCALL IntIsWindowVisible(PWND Wnd) { return TRUE; }
DWORD FASTCALL IntGetWindowDisplayAffinity(PWND Wnd) { return Affinity; }
BOOL FASTCALL IntLayeredHasNoContent(PWND Wnd) { return FALSE; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
HBITMAP NTAPI GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap,
                                ULONG cjSizeImage, PVOID pvBits, FLONG flags)
{
    HOST_CHECK(cjSizeImage <= sizeof(PicturePixels));
    Picture.SurfObj.iBitmapFormat = BMF_32BPP;
    Picture.SurfObj.sizlBitmap.cx = nWidth;
    Picture.SurfObj.sizlBitmap.cy = nHeight;
    Picture.SurfObj.lDelta = cjWidthBytes;
    Picture.SurfObj.pvScan0 = PicturePixels;
    return (HBITMAP)&Picture;
}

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

LONG NTAPI UserGetSystemMetrics(ULONG Index) { return 23; }
VOID FASTCALL NC_GetInsideRect(PWND Wnd, RECT *Rect) { RECTL_vSetRect(Rect, 8, 8, 312, 232); }

VOID FASTCALL DC_vUpdateWorldToDevice(PDC pdc)
{
    PMATRIX Matrix = &pdc->pdcattr->mxWorldToDevice;

    Matrix->flAccel = XFORM_SCALE | XFORM_UNITY | XFORM_NO_TRANSLATION;
    FLOATOBJ_SetLong(&Matrix->efM11, 1);
    FLOATOBJ_SetLong(&Matrix->efM22, 1);
}

VOID NTAPI KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN State) { Event->Header.SignalState = State; }
LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { Event->Header.SignalState = 1; return 0; }

/* Every picture has its own color: the number of waits so far */
static void Answer(void)
{
    const LONG Width = g_Redirects[0].Redirect.cx, Height = g_Redirects[0].Redirect.cy;
    DWM_CHROME_COPY Copy = {0};

    for (LONG Index = 0; Index < Width * Height; ++Index)
        Drawn[Index] = 0xFF000000 | Waits;
    Copy.Request = g_ChromeSequence;
    Copy.Pixels = (ULONG_PTR)Drawn;
    Copy.Width = Width;
    Copy.Height = Height;
    Copy.Pitch = Width * sizeof(ULONG);
    Current = &Compositor;
    HOST_CHECK(IntCompositionDwmChrome(&Copy) == STATUS_SUCCESS);
    Current = &Caller;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    ULONGLONG End = Clock100ns + (ULONGLONG)-Timeout->QuadPart;

    HOST_CHECK(!Entered && Timeout->QuadPart < 0);
    ++Waits;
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
    Answer();
    UserLeave();
    return STATUS_SUCCESS;
}

static LONG Pictures(void)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

/* The compositor answers when it fetches its next frame, which it does once the one it draws is done */
static void Read(const char *Name, BOOL FullContent, BOOL Drawing, ULONGLONG Answer, BOOL Answered, ULONGLONG End)
{
    PSURFACE Backing = NULL, Result;

    Entered = TRUE;
    IntCompositionDropChrome(&Window);
    IntCompositionContentTaken();
    Entered = FALSE;
    Clock100ns = 0;
    Affinity = WDA_NONE;
    AnswerAt = Answer;
    g_DwmFramePresented = 9;
    g_DwmFrameIssued = Drawing ? 10 : 9;
    PictureLocks = RedirectedReferences = 0;
    Result = IntCompositionReadChrome((HDC)&WindowDc, NULL, NULL, FullContent, &Backing, NULL);
    HOST_CHECK_MSG(Result == (Answered ? &Picture : NULL), "%s: the read gives %p", Name, Result);
    HOST_CHECK_MSG(Backing == (Answered ? &Redirected : NULL), "%s: the backing is %p", Name, Backing);
    HOST_CHECK_MSG(Clock100ns == End, "%s: the read ended at %llu, not %llu", Name, Clock100ns, End);
    HOST_CHECK_MSG(PictureLocks == Answered && RedirectedReferences == Answered, "%s: %d picture locks, %d references", Name,
                   PictureLocks, RedirectedReferences);
    HOST_CHECK_MSG(IsListEmpty(&g_ChromeReads) && !Entered, "%s: the request or the lock is left behind", Name);
    HOST_CHECK_MSG(Pictures() == (Answered && !FullContent), "%s: %d pictures are kept", Name, Pictures());
}

enum
{
    WholeWindow, LargerArea, CaptionPixel, SeeThroughPixel, FramePixel, FrameArea, FullPrint
};

enum
{
    ChangeNothing, ChangeDamage, ChangeDirtyFrame, ChangeOtherFrame, ChangeSameFrame,
    ChangeContent, ChangeNewPresent, ChangeIssuedPresent, ChangeNewSurface, ChangeResize, ChangeOtherWindow,
    ChangeChildShown, ChangeProtected, ChangePlace, ChangeMinimized
};

static void Present(BOOL Fetched)
{
    Entered = TRUE;
    if (Fetched)
        IntCompositionFrameIssued(FALSE);
    Current = &Compositor;
    HOST_CHECK(IntCompositionDwmPresented(DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    Current = &Caller;
    Entered = FALSE;
}

static ULONG ReadPixel(LONG x, LONG y, int Part)
{
    static const RECTL Inside = {8, 31, 312, 232}, Outside = {8, 31, 313, 232};
    const RECTL *Area = Part == FrameArea ? &Inside : Part == LargerArea ? &Outside : NULL;
    const BOOL OnePixel = Part == FramePixel || Part == CaptionPixel || Part == SeeThroughPixel;
    const POINTL Point = {x, y}, *Single = OnePixel ? &Point : NULL;
    PSURFACE Backing = NULL, Result = IntCompositionReadChrome((HDC)&WindowDc, Single, Area, Part == FullPrint, &Backing, NULL);
    ULONG Pixel;

    HOST_CHECK(!Entered && IsListEmpty(&g_ChromeReads));
    if (!Result)
    {
        HOST_CHECK(!Backing);
        return CLR_INVALID;
    }
    HOST_CHECK(Backing == &Redirected);
    if (Result->SurfObj.sizlBitmap.cx == 1)
        x = y = 0;
    Pixel = *((PULONG)((PUCHAR)Result->SurfObj.pvScan0 + y * Result->SurfObj.lDelta) + x);
    SURFACE_ShareUnlockSurface(Result);
    GDIOBJ_vDereferenceObject(&Backing->BaseObject);
    return Pixel;
}

/* A read waits for the compositor only when something changed since the last one, and never gives an old picture */
static void ReadAgain(const char *Name, int Change, int Part, BOOL Wait)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];
    const LONG x = Part == CaptionPixel ? 50 : 100, y = Part == CaptionPixel ? 10 : 100;
    ULONG First, Second, Expected;
    LONG Before;

    AnswerAt = Clock100ns;
    Affinity = WDA_NONE;
    PictureLocks = RedirectedReferences = 0;
    g_DwmFramePresented = g_DwmFrameIssued;
    InterlockedExchange(&g_CompositionDamaged, FALSE);
    Entry->Redirect.cx = 320;
    Entry->Redirect.DxFlags = Part == SeeThroughPixel ? DWM_DX_PUBLISH_PREMULTIPLIED : 0;
    Entry->Redirect.DxClientX = 8;
    Entry->Redirect.DxGeneration = 1;
    Entry->Redirect.DxIssuedUpdateId = Entry->Redirect.DxPublishedUpdateId = 1;
    Window.head.h = (HANDLE)&Window;
    Window.spwndChild = NULL;
    Entered = TRUE;
    IntCompositionDropChrome(&Window);
    IntCompositionContentTaken();
    Entered = FALSE;
    Before = Waits;
    First = ReadPixel(100, 100, WholeWindow);
    HOST_CHECK_MSG(Waits == Before + 1 && First == (0xFF000000 | Waits), "%s: the first read waited %d times and gives %08x",
                   Name, Waits - Before, First);
    Entered = TRUE;
    switch (Change)
    {
        case ChangeDamage: IntCompositionMarkDamage(FALSE); break;
        case ChangeDirtyFrame: IntCompositionFrameIssued(TRUE); break;
        case ChangeContent: IntCompositionContentTaken(); break;
        case ChangeNewPresent: Entry->Redirect.DxIssuedUpdateId = Entry->Redirect.DxPublishedUpdateId = 2; break;
        case ChangeIssuedPresent: Entry->Redirect.DxIssuedUpdateId = 2; break;
        case ChangeNewSurface: Entry->Redirect.DxGeneration = 2; break;
        case ChangeResize: Entry->Redirect.cx = 310; break;
        case ChangeOtherWindow: Window.head.h = (HANDLE)&Child; break;
        case ChangePlace: Entry->Redirect.DxClientX = 9; break;
        case ChangeChildShown: Window.spwndChild = &Child; break;
        case ChangeProtected: Affinity = WDA_MONITOR; IntCompositionDropChrome(&Window); break;
    }
    Entered = FALSE;
    if (Change == ChangeSameFrame || Change == ChangeOtherFrame)
        Present(FALSE);
    if (Change == ChangeOtherFrame)
        Present(TRUE);
    Before = Waits;
    Second = ReadPixel(x, y, Part);
    HOST_CHECK_MSG(Waits == Before + Wait, "%s: the second read waited %d times, expected %d", Name, Waits - Before, Wait);
    Expected = Change == ChangeChildShown ? 0 : Change == ChangeProtected ? CLR_INVALID : 0xFF000000 | Waits;
    HOST_CHECK_MSG(Second == Expected, "%s: the second read gives %08x, expected %08x", Name, Second, Expected);
    if (Change == ChangeChildShown)
    {
        HOST_CHECK(ReadPixel(100, 100, FramePixel) == 0);
        HOST_CHECK(ReadPixel(200, 100, FramePixel) == First);
    }
    if (Change == ChangeNothing && Part == FramePixel)
    {
        Before = Waits;
        for (LONG Index = 0; Index < 1000; ++Index)
            ReadPixel(8 + Index % 304, 31 + Index % 201, FramePixel);
        HOST_CHECK_MSG(Waits == Before, "1000 pixel reads of an unchanged window waited %d times", Waits - Before);
    }
    HOST_CHECK_MSG(PictureLocks == 0 && RedirectedReferences == 0, "%s: %d picture locks, %d references are left", Name,
                   PictureLocks, RedirectedReferences);
    HOST_CHECK_MSG(Pictures() == (Change != ChangeProtected), "%s: %d pictures are kept", Name, Pictures());
}

/* The picture of an opaque frame is kept for a second after the last read, every other one only while it is current */
static void Keeps(const char *Name, int Change, BOOL Old, BOOL Kept)
{
    ReadAgain(Name, ChangeNothing, FramePixel, FALSE);
    if (Old)
        Clock100ns += SECOND + 1;
    HOST_CHECK_MSG(Pictures() == 1, "%s: %d pictures are kept before", Name, Pictures());
    Entered = TRUE;
    switch (Change)
    {
        case ChangeDirtyFrame: IntCompositionFrameIssued(TRUE); break;
        case ChangeContent: IntCompositionContentTaken(); break;
        case ChangeNewPresent:
            g_Redirects[0].Redirect.DxIssuedUpdateId = g_Redirects[0].Redirect.DxPublishedUpdateId = 2;
            IntCompositionFrameIssued(TRUE);
            break;
        case ChangeMinimized:
            Window.style |= WS_MINIMIZE;
            IntCompositionFrameIssued(TRUE);
            Window.style &= ~WS_MINIMIZE;
            break;
        case ChangeProtected: IntCompositionDropChrome(&Window); break;
        case ChangeOtherWindow: IntCompositionDropChrome(&Child); break;
    }
    Entered = FALSE;
    if (Change == ChangeOtherFrame)
    {
        Present(FALSE);
        Present(TRUE);
    }
    HOST_CHECK_MSG(Pictures() == Kept, "%s: %d pictures are kept after, expected %d", Name, Pictures(), Kept);
}

/* A commit of DirectComposition content is not known before the compositor takes it, so a print always asks for it */
static void PrintAgain(void)
{
    ULONG Color;
    LONG Before;

    ReadAgain("before a print", ChangeNothing, FramePixel, FALSE);
    for (LONG Index = 0; Index < 3; ++Index)
    {
        Before = Waits;
        Color = ReadPixel(100, 100, FullPrint);
        HOST_CHECK_MSG(Waits == Before + 1 && Color == (0xFF000000 | Waits), "print %d waited %d times and gives %08x", Index,
                       Waits - Before, Color);
        HOST_CHECK_MSG(Pictures() == 1, "%d pictures are kept after print %d", Pictures(), Index);
    }
    Before = Waits;
    Color = ReadPixel(100, 100, FramePixel);
    HOST_CHECK_MSG(Waits == Before && Color == (0xFF000000 | (Waits - 3)), "a read after the prints waited %d times and gives %08x",
                   Waits - Before, Color);
}

int main(void)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];

    g_DwmAttached = TRUE;
    g_DwmProcess = (PEPROCESS)&Compositor;
    WindowDc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    WindowDc.pdcattr = &WindowDc.dcattr;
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

    for (int FullContent = FALSE; FullContent <= TRUE; ++FullContent)
    {
        ProtectWhileWaiting = FALSE;
        Read("prompt answer", FullContent, FALSE, SECOND, TRUE, SECOND);
        Read("slow frame", FullContent, TRUE, 12 * SECOND, TRUE, 12 * SECOND);
        Read("no frame fetched", FullContent, FALSE, MAXULONGLONG, FALSE, 5 * SECOND);
        Read("frame that never ends", FullContent, TRUE, MAXULONGLONG, FALSE, 30 * SECOND);
        ProtectWhileWaiting = TRUE;
        Read("protected before the answer", FullContent, FALSE, SECOND, FALSE, SECOND);
    }
    ProtectWhileWaiting = FALSE;

    Entry->Redirect.DxWindow = (ULONG_PTR)&Window;
    Entry->Redirect.DxClientX = 8;
    Entry->Redirect.DxClientY = 31;
    Entry->Redirect.DxDrawWidth = 304;
    Entry->Redirect.DxDrawHeight = 201;
    Child.head.h = (HANDLE)&Child;
    Child.head.pti = &Thread;
    Child.spwndParent = &Window;
    Child.style = WS_CHILD | WS_VISIBLE;
    RECTL_vSetRect(&Child.rcWindow, 90, 90, 110, 110);
    ReadAgain("unchanged", ChangeNothing, WholeWindow, FALSE);
    ReadAgain("unchanged, one pixel", ChangeNothing, FramePixel, FALSE);
    ReadAgain("unchanged, a caption pixel", ChangeNothing, CaptionPixel, FALSE);
    ReadAgain("the frame of the picture is presented", ChangeSameFrame, WholeWindow, FALSE);
    ReadAgain("a child covers the frame", ChangeChildShown, WholeWindow, FALSE);
    ReadAgain("the window is protected", ChangeProtected, WholeWindow, FALSE);
    ReadAgain("the window is protected, one pixel", ChangeProtected, FramePixel, FALSE);
    for (int Part = WholeWindow; Part <= FrameArea; ++Part)
    {
        static const char *const Names[] = {"whole window", "larger area", "caption pixel", "see-through pixel",
                                            "frame pixel", "frame area"};

        ReadAgain(Names[Part], ChangeDamage, Part, Part < FramePixel);
        ReadAgain(Names[Part], ChangeDirtyFrame, Part, Part < FramePixel);
        ReadAgain(Names[Part], ChangeOtherFrame, Part, Part < FramePixel);
        ReadAgain(Names[Part], ChangeContent, Part, Part < FramePixel);
        ReadAgain(Names[Part], ChangeNewPresent, Part, TRUE);
        ReadAgain(Names[Part], ChangeIssuedPresent, Part, TRUE);
        ReadAgain(Names[Part], ChangeNewSurface, Part, TRUE);
        ReadAgain(Names[Part], ChangePlace, Part, TRUE);
        ReadAgain(Names[Part], ChangeResize, Part, TRUE);
        ReadAgain(Names[Part], ChangeOtherWindow, Part, TRUE);
    }
    Keeps("a frame with changes", ChangeDirtyFrame, FALSE, TRUE);
    Keeps("a frame with changes, no more reads", ChangeDirtyFrame, TRUE, FALSE);
    Keeps("another frame was presented", ChangeOtherFrame, FALSE, TRUE);
    Keeps("another frame was presented, no more reads", ChangeOtherFrame, TRUE, FALSE);
    Keeps("new composition content", ChangeContent, FALSE, TRUE);
    Keeps("new composition content, no more reads", ChangeContent, TRUE, FALSE);
    Keeps("a new present", ChangeNewPresent, FALSE, FALSE);
    Keeps("the window is minimized", ChangeMinimized, FALSE, FALSE);
    Keeps("the window was protected or destroyed", ChangeProtected, FALSE, FALSE);
    Keeps("another window was protected or destroyed", ChangeOtherWindow, FALSE, TRUE);
    PrintAgain();
    return HOST_CHECK_DONE();
}
