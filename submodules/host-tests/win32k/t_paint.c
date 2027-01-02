/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window painting: update regions, WM_PAINT, WM_NCPAINT, WM_ERASEBKGND and RedrawWindow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/paint.c"
#include <hostrt.h>
#include "unscaled.h"
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#define MAX_OBJECTS 512
#define MAX_LOG 64
#define MAX_DCS 4

typedef struct _FAKE_REGION
{
    W32K_REGION Region;
    BOOLEAN Live;
    BOOLEAN Kernel;
} FAKE_REGION, *PFAKE_REGION;

typedef struct _LOGGED
{
    PW32K_WINDOW Window;
    UINT Message;
    WPARAM Wparam;
    BOOLEAN BeginPaint;
} LOGGED;

typedef struct _EXPECTED
{
    PW32K_WINDOW Window;
    UINT Message;
    LONG Wparam;
    LONG BeginPaint;
    BOOLEAN Optional;
} EXPECTED;

typedef struct _FAKE_DC
{
    BOOLEAN InUse;
    PW32K_WINDOW Window;
    HRGN Clip;
    ULONG Flags;
} FAKE_DC;

static PFAKE_REGION Objects[MAX_OBJECTS];
static ULONG ObjectCount = 1;
static LONG LockDepth;
static ULONG LastError;
static LOGGED Log[MAX_LOG];
static ULONG LogCount;
static LONG InBeginPaint;
static FAKE_DC Dcs[MAX_DCS];
static LRESULT EraseResult = 1;
static jmp_buf ThreadDeath;
static BOOLEAN DieInPaint;

static W32K_DESKTOP DesktopObject;
static W32K_THREAD Thread1;
static W32K_QUEUE Queue1;
static int EThread1;
static W32K_CLASS TestClass;
static W32K_WINDOW DesktopWindow, Main, Parent, Child;
static PW32K_WINDOW Windows[] = { &DesktopWindow, &Main, &Parent, &Child };

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN W32kWindowAlive(PW32K_WINDOW Window) { return Window != NULL && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED); }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
VOID W32kResetScrollPainted(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kCompositionPaintOpened(PW32K_WINDOW Window) { HOST_CHECK(Window != NULL && LockDepth > 0); }
VOID W32kCompositionPaintClosed(PW32K_WINDOW Window) { HOST_CHECK(Window != NULL && LockDepth > 0); }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { LastError = (ULONG)Status; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread1; }
VOID NTAPI W32kCleanupThreadLocks(PW32K_THREAD W32Thread) __attribute__((weak));

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;

    HOST_CHECK(W32kIsUserLocked());
    HOST_CHECK_MSG(Header->References > 0, "window %p referenced after its last reference", Header->Handle);
    Header->References++;
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;

    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(Header->References > 1, "window %p dereferenced below its handle reference", Header->Handle);
    Header->References--;
}

VOID W32kWakeQueue(PW32K_QUEUE Queue, ULONG Bits)
{
    Queue->WakeBits |= Bits;
    Queue->ChangedBits |= Bits;
}

VOID W32kClearQueueBits(PW32K_QUEUE Queue, ULONG Bits)
{
    Queue->WakeBits &= ~Bits;
    Queue->ChangedBits &= ~Bits;
}

PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Desktop)
{
    return Desktop == &DesktopObject ? &DesktopWindow : NULL;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Windows); Index++)
        if (Handle != NULL && W32kWindowHandle(Windows[Index]) == Handle)
            return Windows[Index];
    return NULL;
}

PW32K_WINDOW W32kValidateWindowToChange(HWND Handle) { return W32kValidateWindow(Handle); }

static PFAKE_REGION Lookup(HANDLE Handle)
{
    ULONG Index = W32K_GDI_HANDLE_INDEX(Handle);

    if (Handle == NULL || Index >= ObjectCount || W32K_GDI_HANDLE_TYPE(Handle) != W32kGdiTypeRegion)
        return NULL;
    return Objects[Index];
}

static PFAKE_REGION NewRegion(BOOLEAN Kernel)
{
    PFAKE_REGION Fake = calloc(1, sizeof(*Fake));
    ULONG Index = ObjectCount++;

    HOST_CHECK(Index < MAX_OBJECTS);
    Fake->Region.Header.Handle = (HANDLE)W32K_MAKE_GDI_HANDLE(Index, W32kGdiTypeRegion, 1);
    Fake->Region.Header.References = 1;
    Fake->Live = TRUE;
    Fake->Kernel = Kernel;
    Objects[Index] = Fake;
    return Fake;
}

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    PFAKE_REGION Fake;

    HOST_CHECK(Type == W32kGdiTypeRegion && Size == sizeof(W32K_REGION));
    HOST_CHECK_MSG(Flags & W32K_GDI_CREATE_PUBLIC, "a paint region is created private to the painting process");
    Fake = NewRegion(TRUE);
    Fake->Region.Header.References++;
    *Handle = Fake->Region.Header.Handle;
    return &Fake->Region;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    PFAKE_REGION Fake = Lookup(Handle);

    if (Type != W32kGdiTypeRegion || Fake == NULL || !Fake->Live)
        return NULL;
    Fake->Region.Header.References++;
    return &Fake->Region;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;

    HOST_CHECK_MSG(Header->References > 0, "region %p dereferenced below zero", Header->Handle);
    Header->References--;
}

BOOLEAN NTAPI W32kDeleteGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    PFAKE_REGION Fake = Lookup(Handle);

    if (Type != W32kGdiTypeRegion || Fake == NULL || !Fake->Live)
        return FALSE;
    Fake->Live = FALSE;
    W32kDereferenceGdiObject(&Fake->Region);
    return TRUE;
}

static HRGN MakeRegion(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    PFAKE_REGION Fake = NewRegion(FALSE);

    W32kRgnSetRect(&Fake->Region.Rgn, Left, Top, Right, Bottom);
    return (HRGN)Fake->Region.Header.Handle;
}

static ULONG LiveKernelRegions(VOID)
{
    ULONG Index, Count = 0;

    for (Index = 1; Index < ObjectCount; Index++)
        if (Objects[Index]->Kernel && Objects[Index]->Live)
            Count++;
    return Count;
}

static FAKE_DC *FakeDc(HDC Dc)
{
    ULONG_PTR Index = (ULONG_PTR)Dc - 0x100;

    return Index < MAX_DCS ? &Dcs[Index] : NULL;
}

HDC W32kGetDcEx(PW32K_WINDOW Window, HRGN Clip, ULONG Flags)
{
    ULONG Index;

    HOST_CHECK(W32kIsUserLockedExclusive());
    if (Clip == NULL)
    {
        HOST_CHECK(Flags == (DCX_WINDOW | DCX_CACHE) || Flags == W32K_DCX_USESTYLE);
    }
    else
    {
        HOST_CHECK_MSG(Lookup(Clip) != NULL && Lookup(Clip)->Live, "the paint DC gets no live clip region");
        HOST_CHECK(Flags & DCX_INTERSECTRGN);
        HOST_CHECK(Flags & W32K_DCX_USESTYLE);
    }
    for (Index = 0; Index < MAX_DCS; Index++)
    {
        if (Dcs[Index].InUse)
            continue;
        Dcs[Index].InUse = TRUE;
        Dcs[Index].Window = Window;
        Dcs[Index].Clip = Clip;
        Dcs[Index].Flags = Flags;
        return (HDC)(ULONG_PTR)(0x100 + Index);
    }
    HOST_CHECK_MSG(FALSE, "more than %u paint DCs in use", MAX_DCS);
    return NULL;
}

VOID W32kClientAreaRect(PW32K_WINDOW Window, PRECT Rect)
{
    Rect->left = max(Window->ClientRect.left, Window->WindowRect.left);
    Rect->top = max(Window->ClientRect.top, Window->WindowRect.top);
    Rect->right = min(Window->ClientRect.right, Window->WindowRect.right);
    Rect->bottom = min(Window->ClientRect.bottom, Window->WindowRect.bottom);
}

INT W32kGetAppClipBox(HDC Dc, PRECT Result, PRECT VisRect)
{
    FAKE_DC *Fake = FakeDc(Dc);
    PFAKE_REGION Region;

    (VOID)VisRect;
    HOST_CHECK(Fake != NULL && Fake->InUse);
    if (Fake->Clip == NULL)
    {
        HOST_CHECK(Fake->Flags == W32K_DCX_USESTYLE);
        W32kClientAreaRect(Fake->Window, Result);
        W32kOffsetRect(Result, -Fake->Window->ClientRect.left, -Fake->Window->ClientRect.top);
        return SIMPLEREGION;
    }
    Region = Lookup(Fake->Clip);
    *Result = Region->Region.Rgn.Extents;
    if (W32kRgnComplexity(&Region->Region.Rgn) == NULLREGION)
    {
        RtlZeroMemory(Result, sizeof(*Result));
        return NULLREGION;
    }
    W32kOffsetRect(Result, -Fake->Window->ClientRect.left, -Fake->Window->ClientRect.top);
    return W32kRgnComplexity(&Region->Region.Rgn);
}

BOOLEAN W32kReleaseDc(HDC Dc, BOOLEAN EndPaint)
{
    FAKE_DC *Fake = FakeDc(Dc);

    HOST_CHECK(W32kIsUserLockedExclusive());
    if (Fake == NULL || !Fake->InUse)
        return FALSE;
    HOST_CHECK(EndPaint == ((Fake->Flags & W32K_DCX_USESTYLE) != 0));
    if (Fake->Clip != NULL)
        W32kDeleteGdiHandle(Fake->Clip, W32kGdiTypeRegion);
    Fake->InUse = FALSE;
    return TRUE;
}

BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW TopLevel) { (VOID)TopLevel; return FALSE; }

BOOLEAN W32kGetWindowVisibleRegion(PW32K_WINDOW Window, ULONG Flags, PW32K_RGN Region)
{
    (VOID)Flags;
    W32kRgnInitialize(Region);
    if (W32kIsPaintVisible(Window))
        W32kRgnSetRect(Region, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                       Window->WindowRect.bottom);
    return TRUE;
}

static LRESULT TestProc(PW32K_WINDOW Window, UINT Message, WPARAM Wparam)
{
    PAINTSTRUCT Paint;
    HDC Dc;

    HOST_CHECK(W32kIsUserLockedExclusive());
    if (Window != &DesktopWindow && LogCount < MAX_LOG)
    {
        Log[LogCount].Window = Window;
        Log[LogCount].Message = Message;
        Log[LogCount].Wparam = Wparam;
        Log[LogCount].BeginPaint = InBeginPaint > 0;
        LogCount++;
    }
    switch (Message)
    {
        case WM_PAINT:
            if (DieInPaint)
            {
                DieInPaint = FALSE;
                longjmp(ThreadDeath, 1);
            }
            InBeginPaint++;
            Dc = W32kBeginPaint(Window, &Paint);
            InBeginPaint--;
            if (Dc != NULL)
                W32kEndPaint(Window, Dc);
            return 0;
        case WM_ERASEBKGND:
            return EraseResult;
        case WM_NCPAINT:
            HOST_CHECK_MSG(Wparam == 1 || (Lookup((HRGN)Wparam) != NULL && Lookup((HRGN)Wparam)->Live),
                           "WM_NCPAINT gets a region that is not live");
            return 0;
        default:
            return 0;
    }
}

LRESULT W32kSendMessage(PW32K_WINDOW Window, UINT Message, WPARAM Wparam, LPARAM Lparam, BOOLEAN KernelLparam)
{
    (VOID)Lparam;
    (VOID)KernelLparam;
    return TestProc(Window, Message, Wparam);
}

static VOID SetRectFields(PRECT Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static VOID MakeWindow(PW32K_WINDOW Window, PW32K_WINDOW ParentWindow, PW32K_THREAD Thread, ULONG Style, RECT Frame,
                       RECT Client, ULONG Handle)
{
    memset(Window, 0, sizeof(*Window));
    Window->Header.Handle = (HANDLE)(ULONG_PTR)Handle;
    Window->Header.References = 1;
    Window->Parent = ParentWindow;
    Window->Class = &TestClass;
    Window->Thread = Thread;
    Window->Desktop = &DesktopObject;
    Window->Style = Style;
    Window->WindowRect = Frame;
    Window->ClientRect = Client;
    InitializeListHead(&Window->Children);
    InitializeListHead(&Window->SiblingLink);
    if (ParentWindow != NULL)
        InsertTailList(&ParentWindow->Children, &Window->SiblingLink);
}

static VOID Setup(VOID)
{
    RECT Frame, Client;

    Thread1.Thread = (PETHREAD)&EThread1;
    Thread1.Desktop = &DesktopObject;
    Thread1.FullState = &Queue1;

    SetRectFields(&Frame, 0, 0, 1000, 800);
    MakeWindow(&DesktopWindow, NULL, NULL, WS_VISIBLE | WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, Frame, Frame,
               0x10010);
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;

    SetRectFields(&Frame, 100, 100, 300, 300);
    SetRectFields(&Client, 104, 127, 296, 296);
    MakeWindow(&Main, &DesktopWindow, &Thread1, WS_VISIBLE | WS_OVERLAPPEDWINDOW, Frame, Client, 0x10020);

    SetRectFields(&Frame, 400, 100, 600, 300);
    SetRectFields(&Client, 404, 127, 596, 296);
    MakeWindow(&Parent, &DesktopWindow, &Thread1, WS_OVERLAPPEDWINDOW, Frame, Client, 0x10030);
    SetRectFields(&Frame, 414, 137, 514, 237);
    SetRectFields(&Client, 415, 138, 513, 236);
    MakeWindow(&Child, &Parent, &Thread1, WS_CHILD | WS_VISIBLE | WS_BORDER, Frame, Client, 0x10040);
}

static PW32K_DESKTOP InputDesktop;
static BOOLEAN InputLeaves;
static ULONG DisplayMessages, DisplayLastSize, DisplayLastDepth;

PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return InputDesktop; }
VOID W32kFlipDisplayChanged(VOID) { HOST_CHECK(LockDepth > 0); }
VOID W32kInvalidateDces(VOID) { HOST_CHECK(LockDepth > 0); }
VOID W32kUpdateWindowView(PW32K_WINDOW Window) { HOST_CHECK(Window != NULL); }
VOID W32kMoveWindowsWithDisplays(PW32K_DESKTOP Desktop, const W32K_OLD_MONITORS *Old) { HOST_CHECK(Desktop == &DesktopObject); (VOID)Old; }
VOID W32kMoveForegroundToDesktop(PW32K_DESKTOP Desktop) { if (InputLeaves) InputDesktop = NULL; (VOID)Desktop; }
VOID W32kDesktopSwitchRight(VOID) { }
static RECT VirtualScreen = { 0, 0, 640, 480 };
VOID W32kGetScreenRect(PRECT Rect) { SetRectFields(Rect, 0, 0, 640, 480); }
VOID W32kGetDesktopRect(PRECT Rect) { *Rect = VirtualScreen; }
BOOLEAN W32kHasLayer(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
VOID W32kUpdateLayersBelow(PW32K_WINDOW Root) { HOST_CHECK(Root != NULL); }
BOOLEAN W32kIsCompositorAttached(VOID) { return FALSE; }
VOID W32kQueueDpiFollow(PW32K_WINDOW Window) { HOST_CHECK(Window == &Main); }
VOID W32kFreeSnapshot(HWND *Handles, PW32K_POOL_LOCK Lock) { (VOID)Handles; (VOID)Lock; }

ULONG W32kSnapshotTopLevel(PW32K_DESKTOP Desktop, HWND **Handles, PW32K_POOL_LOCK Lock)
{
    static HWND TopLevel[1];

    HOST_CHECK(Desktop == &DesktopObject);
    (VOID)Lock;
    TopLevel[0] = W32kWindowHandle(&Main);
    *Handles = TopLevel;
    return 1;
}

BOOLEAN W32kSendNotifyMessage(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
{
    HOST_CHECK(Handle == W32kWindowHandle(&Main));
    HOST_CHECK(Message == WM_DISPLAYCHANGE);
    DisplayMessages++;
    DisplayLastDepth = (ULONG)WParam;
    DisplayLastSize = (ULONG)LParam;
    return TRUE;
}

static VOID Flush(VOID)
{
    PW32K_WINDOW Window;
    ULONG Rounds = 0;

    W32kEnterUserExclusive();
    while ((Window = W32kFindWindowToRepaint(&Thread1, NULL)) != NULL)
    {
        HOST_CHECK_MSG(++Rounds < 32, "WM_PAINT keeps coming for %p", W32kWindowHandle(Window));
        if (Rounds >= 32)
            break;
        TestProc(Window, WM_PAINT, 0);
        W32kPaintAfterDispatch(Window);
    }
    W32kLeaveUser();
}

static VOID Redraw(PW32K_WINDOW Window, HRGN Region, const RECT *Rect, UINT Flags)
{
    HOST_CHECK(NtUserRedrawWindow(Window != NULL ? W32kWindowHandle(Window) : NULL, Rect, Region, Flags));
    HOST_CHECK(LockDepth == 0);
}

static VOID RedrawRect(PW32K_WINDOW Window, LONG Left, LONG Top, LONG Right, LONG Bottom, UINT Flags)
{
    RECT Rect;

    SetRectFields(&Rect, Left, Top, Right, Bottom);
    Redraw(Window, NULL, &Rect, Flags);
}

static VOID RedrawRgn(PW32K_WINDOW Window, LONG Left, LONG Top, LONG Right, LONG Bottom, UINT Flags)
{
    Redraw(Window, MakeRegion(Left, Top, Right, Bottom), NULL, Flags);
}

static VOID CheckUpdateAt(int Line, PW32K_WINDOW Window, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    HRGN Out = MakeRegion(0, 0, 0, 0);
    W32K_RGN Wanted;
    INT Type;

    W32kRgnInitialize(&Wanted);
    W32kRgnSetRect(&Wanted, Left, Top, Right, Bottom);
    Type = NtUserGetUpdateRgn(W32kWindowHandle(Window), Out, FALSE);
    HOST_CHECK_MSG(Type == W32kRgnComplexity(&Wanted), "line %d: GetUpdateRgn gives %d, wanted %d", Line, Type,
                   W32kRgnComplexity(&Wanted));
    HOST_CHECK_MSG(W32kRgnEqual(&Lookup(Out)->Region.Rgn, &Wanted),
                   "line %d: update region %ld,%ld-%ld,%ld, wanted %ld,%ld-%ld,%ld", Line,
                   (long)Lookup(Out)->Region.Rgn.Extents.left, (long)Lookup(Out)->Region.Rgn.Extents.top,
                   (long)Lookup(Out)->Region.Rgn.Extents.right, (long)Lookup(Out)->Region.Rgn.Extents.bottom,
                   (long)Left, (long)Top, (long)Right, (long)Bottom);
    W32kRgnFree(&Wanted);
    HOST_CHECK_MSG(LiveKernelRegions() == 0, "line %d: %lu paint regions leak", Line, (unsigned long)LiveKernelRegions());
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK_MSG(Thread1.ThreadLocks == NULL, "line %d: a thread lock outlives its call", Line);
}
#define CheckUpdate(...) CheckUpdateAt(__LINE__, __VA_ARGS__)
#define CheckNoUpdate(Window) CheckUpdateAt(__LINE__, Window, 0, 0, 0, 0)

static VOID CheckSequenceAt(int Line, const char *Name, const EXPECTED *Expected, ULONG Count)
{
    ULONG Got = 0;
    ULONG Want;
    BOOLEAN Match;

    for (Want = 0; Want < Count; Want++)
    {
        Match = Got < LogCount && Log[Got].Window == Expected[Want].Window &&
                Log[Got].Message == Expected[Want].Message &&
                (Expected[Want].Wparam < 0 || Log[Got].Wparam == (WPARAM)Expected[Want].Wparam) &&
                (Expected[Want].BeginPaint < 0 || Log[Got].BeginPaint == (BOOLEAN)Expected[Want].BeginPaint);
        if (Match)
        {
            Got++;
            continue;
        }
        if (Expected[Want].Optional)
            continue;
        HOST_CHECK_MSG(FALSE, "line %d %s: message %lu is %04x to %p (wparam %p, beginpaint %d), wanted %04x to %p",
                       Line, Name, (unsigned long)Got, Got < LogCount ? Log[Got].Message : 0,
                       Got < LogCount ? W32kWindowHandle(Log[Got].Window) : NULL,
                       Got < LogCount ? (PVOID)Log[Got].Wparam : NULL, Got < LogCount ? Log[Got].BeginPaint : -1,
                       Expected[Want].Message, W32kWindowHandle(Expected[Want].Window));
        LogCount = 0;
        return;
    }
    HOST_CHECK_MSG(Got == LogCount, "line %d %s: %lu extra messages, first %04x", Line, Name,
                   (unsigned long)(LogCount - Got), Got < LogCount ? Log[Got].Message : 0);
    LogCount = 0;
}
#define CheckSequence(Name, ...)                                                                                     \
    do                                                                                                               \
    {                                                                                                                \
        static const EXPECTED Expected_[] = { __VA_ARGS__ };                                                         \
        CheckSequenceAt(__LINE__, Name, Expected_, ARRAYSIZE(Expected_));                                            \
    } while (0)
#define CheckEmpty(Name)                                                                                             \
    do                                                                                                               \
    {                                                                                                                \
        HOST_CHECK_MSG(LogCount == 0, "line %d %s: %lu messages, first %04x, wanted none", __LINE__, Name,           \
                       (unsigned long)LogCount, LogCount ? Log[0].Message : 0);                                      \
        LogCount = 0;                                                                                                \
    } while (0)

#define SENT(W, M) { &W, M, -1, -1, FALSE }
#define SENTW(W, M, P) { &W, M, P, -1, FALSE }
#define BEGINPAINT(W, M) { &W, M, -1, 1, FALSE }
#define BEGINPAINTW(W, M, P) { &W, M, P, 1, FALSE }
#define OPTIONAL_BP(W, M) { &W, M, -1, 1, TRUE }

static VOID CheckPaintCount(int Line, ULONG Wanted)
{
    HOST_CHECK_MSG(Queue1.PaintCount == Wanted, "line %d: paint count %lu, wanted %lu", Line,
                   (unsigned long)Queue1.PaintCount, (unsigned long)Wanted);
    HOST_CHECK_MSG(((Queue1.WakeBits & QS_PAINT) != 0) == (Wanted != 0), "line %d: QS_PAINT does not follow the count",
                   Line);
}

static VOID TestUpdateRegion(VOID)
{
    W32K_RGN Both;
    HRGN Out;

    Flush();
    LogCount = 0;
    CheckNoUpdate(&Main);
    CheckPaintCount(__LINE__, 0);

    RedrawRgn(&Main, 10, 10, 20, 20, RDW_INVALIDATE);
    CheckUpdate(&Main, 10, 10, 20, 20);
    CheckPaintCount(__LINE__, 1);
    RedrawRgn(&Main, 20, 20, 30, 30, RDW_INVALIDATE);
    Out = MakeRegion(0, 0, 0, 0);
    HOST_CHECK(NtUserGetUpdateRgn(W32kWindowHandle(&Main), Out, FALSE) == COMPLEXREGION);
    W32kRgnInitialize(&Both);
    W32kRgnSetRect(&Both, 10, 10, 20, 20);
    W32kRgnCombineRect(&Both, &Both, &(RECT){ 20, 20, 30, 30 }, RGN_OR);
    HOST_CHECK_MSG(W32kRgnEqual(&Lookup(Out)->Region.Rgn, &Both), "two invalidations are not united");
    W32kRgnFree(&Both);
    Redraw(&Main, NULL, NULL, RDW_VALIDATE);
    CheckNoUpdate(&Main);
    CheckPaintCount(__LINE__, 0);

    RedrawRgn(&Main, 10, 10, 10, 15, RDW_INVALIDATE);
    CheckNoUpdate(&Main);
    RedrawRect(&Main, 10, 10, 10, 15, RDW_INVALIDATE);
    CheckNoUpdate(&Main);
    RedrawRect(&Main, 0, 0, 0, 0, RDW_INVALIDATE);
    CheckNoUpdate(&Main);
    RedrawRect(&Main, 10, 5, 17, 21, RDW_INVALIDATE);
    CheckUpdate(&Main, 10, 5, 17, 21);
    Redraw(&Main, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);
    RedrawRect(&Main, 5, 30, 5, 10, RDW_INVALIDATE);
    CheckNoUpdate(&Main);
    RedrawRect(&Main, 21, 12, 7, 30, RDW_INVALIDATE);
    CheckUpdate(&Main, 7, 12, 21, 30);
    Redraw(&Main, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);
    RedrawRect(&Main, 21, 30, 7, 12, RDW_INVALIDATE);
    CheckUpdate(&Main, 7, 12, 21, 30);
    Flush();
    CheckSequence("Paint", SENT(Main, WM_PAINT));
    CheckPaintCount(__LINE__, 0);
}

static VOID CheckHeard(ULONG Count, ULONG Width, ULONG Height)
{
    HOST_CHECK_MSG(DisplayMessages == Count, "%u WM_DISPLAYCHANGE, expected %u", (unsigned)DisplayMessages, (unsigned)Count);
    if (Count != 0)
        HOST_CHECK(DisplayLastDepth == 32 && LOWORD(DisplayLastSize) == Width && HIWORD(DisplayLastSize) == Height);
}

/* A desktop follows a display change at once, and its windows hear of it when the input is on it */
static VOID TestDisplayChange(VOID)
{
    static W32K_FULL_DESKTOP Full;
    static W32K_DESKTOP Other;
    RECT Frame = DesktopWindow.WindowRect;

    DesktopObject.FullState = &Full;
    W32kEnterUserExclusive();
    InputDesktop = &DesktopObject;
    W32kDesktopDisplayChanged(&DesktopObject, 32, FALSE, 800, 600, NULL);
    CheckHeard(1, 800, 600);
    W32kInputDesktopSwitched(&DesktopObject);
    CheckHeard(1, 800, 600);

    InputDesktop = &Other;
    DesktopWindow.WindowRect = Frame;
    W32kDesktopDisplayChanged(&DesktopObject, 32, FALSE, 1024, 768, NULL);
    W32kDesktopDisplayChanged(&DesktopObject, 32, FALSE, 640, 480, NULL);
    CheckHeard(1, 800, 600);
    HOST_CHECK(DesktopWindow.WindowRect.right == 640 && DesktopWindow.WindowRect.bottom == 480);
    HOST_CHECK(DesktopWindow.ClientRect.right == 640 && DesktopWindow.ClientRect.bottom == 480);

    InputDesktop = &DesktopObject;
    InputLeaves = TRUE;
    W32kInputDesktopSwitched(&DesktopObject);
    CheckHeard(1, 800, 600);
    InputLeaves = FALSE;
    InputDesktop = &DesktopObject;
    W32kInputDesktopSwitched(&DesktopObject);
    CheckHeard(2, 640, 480);
    W32kInputDesktopSwitched(&DesktopObject);
    CheckHeard(2, 640, 480);
    W32kLeaveUser();

    DesktopWindow.WindowRect = Frame;
    DesktopWindow.ClientRect = Frame;
    DesktopObject.FullState = NULL;
    InputDesktop = NULL;
    LogCount = 0;
    Flush();
    LogCount = 0;
}

/* A window on a monitor left of the main one is repainted with the desktop; the caller counts from the origin of the screen */
static VOID TestDesktopOnTwoMonitors(VOID)
{
    static W32K_FULL_DESKTOP Full;
    RECT Frame = DesktopWindow.WindowRect, MainFrame = Main.WindowRect, MainClient = Main.ClientRect;

    DesktopObject.FullState = &Full;
    W32kEnterUserExclusive();
    InputDesktop = &DesktopObject;
    SetRectFields(&VirtualScreen, -800, 0, 640, 480);
    W32kDesktopDisplayChanged(&DesktopObject, 32, FALSE, 640, 480, NULL);
    W32kLeaveUser();
    HOST_CHECK_MSG(memcmp(&DesktopWindow.WindowRect, &VirtualScreen, sizeof(RECT)) == 0 &&
                   memcmp(&DesktopWindow.ClientRect, &VirtualScreen, sizeof(RECT)) == 0,
                   "the desktop window does not cover both monitors");

    Main.WindowRect.left -= 800;
    Main.WindowRect.right -= 800;
    Main.ClientRect.left -= 800;
    Main.ClientRect.right -= 800;
    Flush();
    CheckNoUpdate(&Main);
    Redraw(NULL, NULL, NULL, RDW_ALLCHILDREN | RDW_INVALIDATE);
    HOST_CHECK_MSG(W32kHasUpdate(&Main), "a window on the second monitor is not repainted with the desktop");
    CheckUpdate(&Main, 0, 0, 192, 169);
    Redraw(&Main, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);
    Redraw(NULL, NULL, &Main.ClientRect, RDW_ALLCHILDREN | RDW_INVALIDATE);
    CheckUpdate(&Main, 0, 0, 192, 169);
    Redraw(&Main, NULL, NULL, RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE);

    SetRectFields(&VirtualScreen, 0, 0, 640, 480);
    Main.WindowRect = MainFrame;
    Main.ClientRect = MainClient;
    DesktopWindow.WindowRect = Frame;
    DesktopWindow.ClientRect = Frame;
    DesktopObject.FullState = NULL;
    InputDesktop = NULL;
    Flush();
    LogCount = 0;
}

static VOID TestDesktopRedraw(VOID)
{
    RECT Empty = { 0, 0, 0, 0 };

    HOST_CHECK(NtUserInvalidateRect(NULL, &Empty, FALSE));
    CheckNoUpdate(&Main);
    CheckEmpty("an empty rectangle of every window");
    HOST_CHECK(NtUserInvalidateRect(NULL, NULL, FALSE));
    CheckUpdate(&Main, 0, 0, 192, 169);
    CheckSequence("InvalidateErase", SENTW(Main, WM_NCPAINT, 1), SENT(Main, WM_ERASEBKGND));
    Flush();
    CheckSequence("Paint", SENT(Main, WM_PAINT));
    Redraw(&Main, NULL, NULL, RDW_VALIDATE);
    CheckNoUpdate(&Main);

    Redraw(NULL, NULL, &Main.WindowRect, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    CheckNoUpdate(&Main);
    CheckEmpty("desktop without RDW_ALLCHILDREN");
    Redraw(NULL, NULL, &Main.WindowRect, RDW_ALLCHILDREN | RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    CheckUpdate(&Main, 0, 0, 192, 169);
    CheckSequence("InvalidateErase", SENTW(Main, WM_NCPAINT, 1), SENT(Main, WM_ERASEBKGND));
    Flush();
    CheckSequence("Paint", SENT(Main, WM_PAINT));

    Redraw(&DesktopWindow, NULL, NULL, RDW_ALLCHILDREN | RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    CheckNoUpdate(&Main);
    CheckEmpty("the desktop handle drops RDW_ALLCHILDREN");

    LastError = 0;
    HOST_CHECK(!NtUserInvalidateRgn(NULL, NULL, FALSE) && LastError == ERROR_INVALID_WINDOW_HANDLE);
    LastError = 0;
    HOST_CHECK(!NtUserValidateRgn(NULL, NULL) && LastError == ERROR_INVALID_WINDOW_HANDLE);
    CheckNoUpdate(&Main);
    Flush();
    CheckEmpty("no paint after the failed calls");
}

static VOID TestFrame(VOID)
{
    PW32K_WINDOW Window;
    HRGN Out;
    RECT Rect;

    RedrawRgn(&Main, -5, -5, 20, 20, RDW_INVALIDATE | RDW_FRAME);
    CheckEmpty("EmptySeq");
    CheckUpdate(&Main, 0, 0, 20, 20);

    RedrawRgn(&Main, 0, 0, 20, 20, RDW_INVALIDATE | RDW_FRAME | RDW_ERASENOW);
    CheckSequence("InvalidateRgn", SENT(Main, WM_NCPAINT));
    Redraw(&Main, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASENOW);
    CheckSequence("InvalidateFull", SENTW(Main, WM_NCPAINT, 1));
    CheckUpdate(&Main, 0, 0, 192, 169);
    Redraw(&Main, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    CheckSequence("InvalidateErase", SENTW(Main, WM_NCPAINT, 1), SENT(Main, WM_ERASEBKGND));
    Redraw(&Main, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASENOW | RDW_UPDATENOW);
    CheckSequence("InvalidatePaint", SENT(Main, WM_PAINT), BEGINPAINTW(Main, WM_NCPAINT, 1));
    CheckNoUpdate(&Main);
    Redraw(&Main, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_UPDATENOW);
    CheckSequence("InvalidateErasePaint", SENT(Main, WM_PAINT), BEGINPAINTW(Main, WM_NCPAINT, 1),
                  OPTIONAL_BP(Main, WM_ERASEBKGND));
    CheckNoUpdate(&Main);
    CheckPaintCount(__LINE__, 0);

    RedrawRgn(&Main, 0, 0, 100, 100, RDW_INVALIDATE);
    RedrawRgn(&Main, 0, 0, 50, 100, RDW_VALIDATE);
    CheckUpdate(&Main, 50, 0, 100, 100);
    RedrawRgn(&Main, 50, 0, 100, 100, RDW_VALIDATE | RDW_ERASENOW);
    CheckEmpty("everything is valid");
    CheckNoUpdate(&Main);

    RedrawRgn(&Main, 0, 0, 100, 100, RDW_INVALIDATE | RDW_ERASE);
    RedrawRgn(&Main, 0, 0, 100, 50, RDW_VALIDATE | RDW_ERASENOW);
    CheckSequence("Erase", SENT(Main, WM_ERASEBKGND));
    CheckUpdate(&Main, 0, 50, 100, 100);

    RedrawRgn(&Main, 0, 0, 100, 100, RDW_INVALIDATE | RDW_ERASE);
    RedrawRgn(&Main, 0, 0, 50, 50, RDW_VALIDATE | RDW_NOERASE | RDW_UPDATENOW);
    CheckSequence("Paint", SENT(Main, WM_PAINT));

    RedrawRgn(&Main, -4, -4, -2, -2, RDW_INVALIDATE | RDW_FRAME);
    RedrawRgn(&Main, -200, -200, -198, -198, RDW_VALIDATE | RDW_NOFRAME | RDW_ERASENOW);
    CheckEmpty("EmptySeq");
    RedrawRgn(&Main, -4, -4, -2, -2, RDW_INVALIDATE | RDW_FRAME);
    RedrawRgn(&Main, -4, -4, -3, -3, RDW_VALIDATE | RDW_NOFRAME);
    RedrawRgn(&Main, 0, 0, 1, 1, RDW_INVALIDATE | RDW_UPDATENOW);
    CheckSequence("Paint", SENT(Main, WM_PAINT));

    RedrawRgn(&Main, -4, -4, -1, -1, RDW_INVALIDATE | RDW_FRAME);
    Redraw(&Main, NULL, NULL, RDW_ERASENOW);
    Flush();
    CheckSequence("InvalidateRgn", SENT(Main, WM_NCPAINT));

    RedrawRgn(&Main, -4, -4, -1, -1, RDW_INVALIDATE | RDW_FRAME);
    W32kEnterUserExclusive();
    Window = W32kFindWindowToRepaint(&Thread1, NULL);
    W32kLeaveUser();
    HOST_CHECK_MSG(Window == &Main, "an invalid frame gives no WM_PAINT");
    Out = MakeRegion(0, 0, 0, 0);
    HOST_CHECK_MSG(NtUserGetUpdateRgn(W32kWindowHandle(&Main), Out, FALSE) == NULLREGION,
                   "GetUpdateRgn reports the frame");
    HOST_CHECK(NtUserGetUpdateRect(W32kWindowHandle(&Main), &Rect, FALSE));
    HOST_CHECK_MSG(!NtUserGetUpdateRect(W32kWindowHandle(&Main), &Rect, TRUE),
                   "GetUpdateRect(TRUE) does not validate the frame");
    W32kEnterUserExclusive();
    TestProc(&Main, WM_PAINT, 0);
    W32kPaintAfterDispatch(&Main);
    W32kLeaveUser();
    Flush();
    CheckSequence("GetUpdateRect", SENT(Main, WM_NCPAINT), SENT(Main, WM_PAINT));
    CheckPaintCount(__LINE__, 0);
    HOST_CHECK(LiveKernelRegions() == 0);
}

static VOID TestParentChild(VOID)
{
    Main.Style &= ~WS_VISIBLE;
    Parent.Style |= WS_VISIBLE;
    Flush();
    LogCount = 0;

    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    Redraw(&Parent, NULL, NULL, RDW_ERASENOW | RDW_ALLCHILDREN);
    CheckSequence("InvalidateParentChild", SENT(Parent, WM_NCPAINT), SENT(Parent, WM_ERASEBKGND),
                  SENT(Child, WM_NCPAINT), SENT(Child, WM_ERASEBKGND));

    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    CheckUpdate(&Child, 0, 0, 39, 39);
    CheckUpdate(&Parent, 0, 0, 50, 50);
    Redraw(&Parent, NULL, NULL, RDW_ERASENOW);
    CheckSequence("InvalidateParent", SENT(Parent, WM_NCPAINT), SENT(Parent, WM_ERASEBKGND));
    Redraw(&Child, NULL, NULL, RDW_ERASENOW);
    CheckEmpty("EraseNow child");
    Flush();
    CheckSequence("ParentPaintNc", SENT(Parent, WM_PAINT), SENT(Child, WM_PAINT), BEGINPAINT(Child, WM_NCPAINT),
                  OPTIONAL_BP(Child, WM_ERASEBKGND));

    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    Redraw(&Parent, NULL, NULL, RDW_ERASENOW);
    CheckSequence("InvalidateParent2", SENT(Parent, WM_NCPAINT), SENT(Parent, WM_ERASEBKGND));
    Redraw(&Child, NULL, NULL, RDW_ERASENOW);
    CheckEmpty("EraseNow child");

    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE);
    Redraw(&Parent, NULL, NULL, RDW_ERASENOW | RDW_ALLCHILDREN);
    CheckSequence("InvalidateParentChild2", SENT(Parent, WM_ERASEBKGND), SENT(Child, WM_NCPAINT),
                  SENT(Child, WM_ERASEBKGND));

    Parent.Style |= WS_CLIPCHILDREN;
    LogCount = 0;
    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    Redraw(&Parent, NULL, NULL, RDW_ERASENOW);
    CheckSequence("InvalidateParentChild3", SENT(Parent, WM_NCPAINT), SENT(Parent, WM_ERASEBKGND),
                  SENT(Child, WM_NCPAINT), SENT(Child, WM_ERASEBKGND));
    Flush();
    LogCount = 0;

    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    CheckUpdate(&Parent, 0, 0, 50, 50);
    Redraw(&Child, NULL, NULL, RDW_UPDATENOW);
    CheckSequence("InvalidateErasePaint2", SENT(Child, WM_PAINT), BEGINPAINT(Child, WM_NCPAINT),
                  OPTIONAL_BP(Child, WM_ERASEBKGND));
    CheckUpdate(&Parent, 0, 0, 50, 50);
    Flush();
    Parent.Style &= ~WS_CLIPCHILDREN;
    LogCount = 0;

    RedrawRect(&Parent, 0, 0, 50, 50, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    CheckUpdate(&Parent, 0, 0, 50, 50);
    Redraw(&Child, NULL, NULL, RDW_UPDATENOW);
    CheckSequence("InvalidateErasePaint2", SENT(Child, WM_PAINT), BEGINPAINT(Child, WM_NCPAINT),
                  OPTIONAL_BP(Child, WM_ERASEBKGND));
    {
        HRGN Out = MakeRegion(0, 0, 0, 0);
        W32K_RGN Wanted;

        W32kRgnInitialize(&Wanted);
        W32kRgnSetRect(&Wanted, 0, 0, 50, 50);
        W32kRgnCombineRect(&Wanted, &Wanted, &(RECT){ 10, 10, 50, 50 }, RGN_DIFF);
        NtUserGetUpdateRgn(W32kWindowHandle(&Parent), Out, FALSE);
        HOST_CHECK_MSG(W32kRgnEqual(&Lookup(Out)->Region.Rgn, &Wanted),
                       "painting a child of a parent without WS_CLIPCHILDREN keeps the parent area invalid");
        W32kRgnFree(&Wanted);
    }
    Flush();
    LogCount = 0;
    CheckPaintCount(__LINE__, 0);
}

static VOID TestInternalPaintAndTeardown(VOID)
{
    RedrawRect(&Child, 0, 0, 0, 0, RDW_INTERNALPAINT);
    CheckPaintCount(__LINE__, 1);
    Flush();
    CheckSequence("internal paint", SENT(Child, WM_PAINT));
    CheckPaintCount(__LINE__, 0);
    Flush();
    CheckEmpty("an internal WM_PAINT comes once");

    Redraw(&Child, NULL, NULL, RDW_INTERNALPAINT);
    Redraw(&Child, NULL, NULL, RDW_NOINTERNALPAINT);
    CheckPaintCount(__LINE__, 0);
    Flush();
    CheckEmpty("RDW_NOINTERNALPAINT cancels the internal paint");

    RedrawRect(&Child, 0, 0, 10, 10, RDW_INVALIDATE | RDW_INTERNALPAINT);
    CheckPaintCount(__LINE__, 2);
    W32kEnterUserExclusive();
    Parent.Style &= ~WS_VISIBLE;
    W32kValidateWindowTree(&Parent);
    W32kLeaveUser();
    CheckPaintCount(__LINE__, 0);
    HOST_CHECK(!W32kHasUpdate(&Child) && !(Child.PaintFlags & W32K_PAINT_INTERNAL));

    Parent.Style |= WS_VISIBLE;
    RedrawRect(&Child, 0, 0, 10, 10, RDW_INVALIDATE | RDW_INTERNALPAINT);
    W32kEnterUserExclusive();
    W32kFreeWindowPaint(&Child);
    W32kLeaveUser();
    CheckPaintCount(__LINE__, 0);
    HOST_CHECK(LiveKernelRegions() == 0);
}

static PW32K_WINDOW RedirectedWindow;
static RECT CopyClip;
static POINT CopySource;
static ULONG Copies;

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window) { return Window == &Child ? &Parent : Window; }
BOOLEAN W32kIsRedirectedTopLevel(PW32K_WINDOW Window) { return Window == RedirectedWindow; }
BOOLEAN W32kIsMirroredWindow(PW32K_WINDOW Window) { return Window != NULL && (Window->ExStyle & WS_EX_LAYOUTRTL) != 0; }

INT W32kSelectDcClipRegion(HDC Handle, const W32K_RGN *Region, INT Mode)
{
    HOST_CHECK(Handle != NULL && Mode == RGN_COPY);
    if (Region != NULL)
        CopyClip = Region->Extents;
    return SIMPLEREGION;
}

BOOL APIENTRY NtGdiBitBlt(HDC Target, INT X, INT Y, INT Width, INT Height, HDC Source, INT SourceX, INT SourceY,
                          DWORD Rop, DWORD Background, FLONG Flags)
{
    (VOID)Background;
    (VOID)Flags;
    HOST_CHECK(Target == Source && Rop == SRCCOPY);
    HOST_CHECK(X == CopyClip.left && Y == CopyClip.top && X + Width == CopyClip.right && Y + Height == CopyClip.bottom);
    CopySource.x = SourceX;
    CopySource.y = SourceY;
    Copies++;
    return TRUE;
}

/* What a move or resize to New repaints and copies; Whole keeps the frame of the window too */
static VOID Reposition(PW32K_WINDOW Window, RECT New, RECT NewClient, BOOLEAN Whole)
{
    RECT OldWindow = Window->WindowRect;
    RECT OldClient = Window->ClientRect;
    W32K_RGN OldVisible;
    RECT Valid[2];
    LONG Width, Height;

    Flush();
    Copies = 0;
    Valid[0] = Whole ? New : NewClient;
    Valid[1] = Whole ? OldWindow : OldClient;
    Width = min(Valid[0].right - Valid[0].left, Valid[1].right - Valid[1].left);
    Height = min(Valid[0].bottom - Valid[0].top, Valid[1].bottom - Valid[1].top);
    Valid[0].right = Valid[0].left + Width;
    Valid[1].right = Valid[1].left + Width;
    Valid[0].bottom = Valid[0].top + Height;
    Valid[1].bottom = Valid[1].top + Height;
    W32kEnterUserExclusive();
    W32kGetWindowVisibleRegion(Window, DCX_WINDOW, &OldVisible);
    Window->WindowRect = New;
    Window->ClientRect = NewClient;
    W32kExposeWindowPos(Window, &OldWindow, &OldClient, &OldVisible, SWP_NOZORDER, Valid);
    W32kRgnFree(&OldVisible);
    W32kLeaveUser();
}

static VOID TestKeptBits(VOID)
{
    RECT Window = Child.WindowRect, Client = Child.ClientRect;
    RECT New = Window, NewClient = Client;
    LONG Width = Client.right - Client.left, Height = Client.bottom - Client.top;

    W32kOffsetRect(&New, 20, 0);
    W32kOffsetRect(&NewClient, 20, 0);
    Reposition(&Child, New, NewClient, TRUE);
    CheckNoUpdate(&Child);
    HOST_CHECK_MSG(W32kHasUpdate(&Parent), "the area a moved child uncovers is not invalidated");
    HOST_CHECK_MSG(Copies == 1 && CopyClip.left - CopySource.x == 20 && CopyClip.top == CopySource.y,
                   "a move by 20 copies %lu times by %ld,%ld", (unsigned long)Copies,
                   (long)(CopyClip.left - CopySource.x), (long)(CopyClip.top - CopySource.y));
    HOST_CHECK(CopyClip.left == New.left - Parent.WindowRect.left && CopyClip.right == New.right - Parent.WindowRect.left);
    Reposition(&Child, Window, Client, TRUE);
    CheckNoUpdate(&Child);

    New = Window;
    NewClient = Client;
    New.right += 30;
    NewClient.right += 30;
    Reposition(&Child, New, NewClient, FALSE);
    CheckUpdate(&Child, Width, 0, Width + 30, Height);
    HOST_CHECK_MSG(Copies == 0, "pixels that stay in place are copied");
    Reposition(&Child, Window, Client, FALSE);
    CheckNoUpdate(&Child);

    Child.ExStyle |= WS_EX_LAYOUTRTL;
    Reposition(&Child, New, NewClient, FALSE);
    HOST_CHECK(Copies == 0 && W32kHasUpdate(&Child));
    Child.ExStyle &= ~WS_EX_LAYOUTRTL;
    Reposition(&Child, Window, Client, FALSE);

    Main.Style |= WS_VISIBLE;
    RedirectedWindow = &Main;
    Window = Main.WindowRect;
    Client = Main.ClientRect;
    New = Window;
    W32kOffsetRect(&New, 50, 60);
    New.right += 100;
    New.bottom += 100;
    NewClient = New;
    Width = Client.right - Client.left;
    Height = Client.bottom - Client.top;
    Reposition(&Main, New, NewClient, FALSE);
    HOST_CHECK_MSG(Copies == 1 && CopyClip.left == 0 && CopyClip.top == 0 && CopyClip.right == Width &&
                   CopyClip.bottom == Height && CopySource.x == Client.left - Window.left &&
                   CopySource.y == Client.top - Window.top,
                   "a client area that reaches the window edge copies %ld,%ld-%ld,%ld from %ld,%ld", (long)CopyClip.left,
                   (long)CopyClip.top, (long)CopyClip.right, (long)CopyClip.bottom, (long)CopySource.x,
                   (long)CopySource.y);
    HOST_CHECK(W32kHasUpdate(&Main));
    RedirectedWindow = NULL;
    Main.WindowRect = Window;
    Main.ClientRect = Client;
    Flush();
}

static VOID TestExpose(VOID)
{
    W32K_RGN OldVisible;
    RECT OldWindow = Child.WindowRect;
    RECT OldClient = Child.ClientRect;

    Flush();
    LogCount = 0;
    W32kEnterUserExclusive();
    W32kGetWindowVisibleRegion(&Child, DCX_WINDOW, &OldVisible);
    W32kOffsetRect(&Child.WindowRect, 20, 0);
    W32kOffsetRect(&Child.ClientRect, 20, 0);
    W32kExposeWindowPos(&Child, &OldWindow, &OldClient, &OldVisible, SWP_NOSIZE | SWP_NOZORDER, NULL);
    W32kRgnFree(&OldVisible);
    W32kLeaveUser();
    CheckUpdate(&Child, 0, 0, 98, 98);
    CheckUpdate(&Parent, 10, 10, 130, 110);
    HOST_CHECK_MSG(W32kHasUpdate(&Parent) && (Parent.PaintFlags & W32K_PAINT_ERASE),
                   "the area a moved child uncovers is not invalidated on its parent");
    Flush();
    LogCount = 0;

    Parent.Style |= WS_CLIPCHILDREN;
    OldWindow = Child.WindowRect;
    OldClient = Child.ClientRect;
    W32kEnterUserExclusive();
    W32kGetWindowVisibleRegion(&Child, DCX_WINDOW, &OldVisible);
    W32kOffsetRect(&Child.WindowRect, 5, 0);
    W32kOffsetRect(&Child.ClientRect, 5, 0);
    W32kExposeWindowPos(&Child, &OldWindow, &OldClient, &OldVisible, SWP_NOSIZE | SWP_NOZORDER, NULL);
    W32kRgnFree(&OldVisible);
    W32kLeaveUser();
    CheckUpdate(&Child, 0, 0, 98, 98);
    CheckUpdate(&Parent, 30, 10, 35, 110);
    W32kOffsetRect(&Child.WindowRect, -5, 0);
    W32kOffsetRect(&Child.ClientRect, -5, 0);
    Parent.Style &= ~WS_CLIPCHILDREN;
    Flush();
    LogCount = 0;

    RedrawRect(&Child, 0, 0, 5, 5, RDW_INVALIDATE);
    W32kEnterUserExclusive();
    W32kGetWindowVisibleRegion(&Child, DCX_WINDOW, &OldVisible);
    Child.Style &= ~WS_VISIBLE;
    OldWindow = Child.WindowRect;
    OldClient = Child.ClientRect;
    W32kExposeWindowPos(&Child, &OldWindow, &OldClient, &OldVisible, SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOMOVE, NULL);
    W32kRgnFree(&OldVisible);
    W32kLeaveUser();
    HOST_CHECK_MSG(W32kHasUpdate(&Parent), "hiding a child does not invalidate its area on the parent");
    HOST_CHECK(!W32kHasUpdate(&Child));
    Flush();
    CheckSequence("hidden child", SENT(Parent, WM_PAINT), OPTIONAL_BP(Parent, WM_ERASEBKGND));
    CheckPaintCount(__LINE__, 0);
    Child.Style |= WS_VISIBLE;
}

static VOID TestThreadDeathInPaint(VOID)
{
    Flush();
    LogCount = 0;
    Child.Style &= ~WS_VISIBLE;
    Main.Style |= WS_VISIBLE;
    RedrawRect(&Main, 0, 0, 10, 10, RDW_INVALIDATE);
    DieInPaint = TRUE;
    if (!setjmp(ThreadDeath))
        NtUserRedrawWindow(W32kWindowHandle(&Main), NULL, NULL, RDW_UPDATENOW);
    HOST_CHECK(!DieInPaint);
    LockDepth = 0;

    W32kEnterUserExclusive();
    if (W32kCleanupThreadLocks != NULL)
        W32kCleanupThreadLocks(&Thread1);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread1.ThreadLocks == NULL, "the thread cleanup leaves thread locks behind");
    HOST_CHECK_MSG(Main.Header.References == 1,
                   "a thread that dies in WM_PAINT keeps %ld references on its window after its cleanup",
                   (long)Main.Header.References - 1);
    LogCount = 0;
}

VOID W32kMirrorClientRgn(PW32K_WINDOW Target, PW32K_RGN Region)
{
    UNREFERENCED_PARAMETER(Target);
    UNREFERENCED_PARAMETER(Region);
}

BOOLEAN W32kHideWindowCaret(PW32K_WINDOW Target)
{
    UNREFERENCED_PARAMETER(Target);
    return FALSE;
}

int main(void)
{
    Setup();
    TestUpdateRegion();
    TestDisplayChange();
    TestDesktopOnTwoMonitors();
    TestDesktopRedraw();
    TestFrame();
    TestParentChild();
    TestInternalPaintAndTeardown();
    TestExpose();
    TestKeptBits();
    TestThreadDeathInPaint();
    HOST_CHECK(LockDepth == 0);
    return HOST_CHECK_DONE();
}
