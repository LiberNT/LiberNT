/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window images the compositor renders for PrintWindow, and screen reads waiting for its mirror
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/dwmread.c"
#include <hostrt.h>
#include <string.h>
#include "flipcalls.h"

#define TARGET_DC ((HDC)(ULONG_PTR)0x3004)
#define MEMORY_DC ((HDC)(ULONG_PTR)0x3008)
#define IMAGE ((HBITMAP)(ULONG_PTR)0x300C)
#define OLD_BITMAP ((HBITMAP)(ULONG_PTR)0x3010)
#define SCREEN_DC ((HDC)(ULONG_PTR)0x3014)
#define WINDOW_DC ((HDC)(ULONG_PTR)0x3018)
#define CHILD_HANDLE ((HWND)(ULONG_PTR)0x1006)
#define WIDTH 6
#define HEIGHT 4
#define SOURCE_PITCH (WIDTH * 4 + 16)
#define BITMAP_PITCH (WIDTH * 4 + 8)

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
static ULONG CopyDrops;
static RECTL LastDamage;
static ULONG WindowDamages;
static BOOLEAN Composed, Shown, Alive;
static ULONG_PTR NcPolicy;
static W32K_BITMAP Image;
static UCHAR ImageBits[BITMAP_PITCH * HEIGHT];
static LONG ImageRefs;
static BOOLEAN ImageFails;
static UCHAR Pixels[SOURCE_PITCH * HEIGHT];
static BOOLEAN Selected;
static ULONG Blits;
static INT BlitWidth, BlitHeight, BlitX, BlitY;
static ULONG DeletedDc, DeletedImage;
static ULONG WaitCalls;
static NTSTATUS EarlyStatus;
static WAIT_HOOK WaitHook;
static NTSTATUS AnswerStatus;
static ULONG AnswerPixels;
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

BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW TopLevel)
{
    HOST_CHECK(TopLevel == &Window && LockDepth == 1);
    return Composed;
}

BOOLEAN W32kIsWindowShown(PW32K_WINDOW Target)
{
    HOST_CHECK(Target == &Window);
    return Shown;
}

BOOLEAN W32kWindowAlive(PW32K_WINDOW Target)
{
    HOST_CHECK(Target == &Window && LockDepth == 1);
    return Alive;
}

static BOOLEAN SameName(PCWSTR First, PCWSTR Second)
{
    while (*First != UNICODE_NULL && *First == *Second)
    {
        First++;
        Second++;
    }
    return *First == *Second;
}

HANDLE W32kGetPropertyByName(PW32K_WINDOW Target, PCWSTR Name)
{
    HOST_CHECK(Target == &Window && LockDepth == 1);
    HOST_CHECK(SameName(Name, DWM_PROP_NC_RENDERING_POLICY));
    return (HANDLE)NcPolicy;
}

PW32K_BITMAP W32kCreateBitmapObject(LONG Width, LONG Height, ULONG BitsPerPixel, ULONG CreateFlags, HBITMAP *Handle)
{
    HOST_CHECK(LockDepth == 1);
    HOST_CHECK(Width == WIDTH && Height == HEIGHT && BitsPerPixel == 32 && CreateFlags == 0);
    if (ImageFails)
        return NULL;
    memset(ImageBits, 0xEE, sizeof(ImageBits));
    Image.Surface.SurfObj.pvScan0 = ImageBits;
    Image.Surface.SurfObj.lDelta = BITMAP_PITCH;
    ImageRefs++;
    *Handle = IMAGE;
    return &Image;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    HOST_CHECK(Object == &Image && ImageRefs == 1);
    ImageRefs--;
}

HDC APIENTRY NtGdiCreateCompatibleDC(HDC Handle)
{
    HOST_CHECK(Handle == TARGET_DC && LockDepth == 1);
    return MEMORY_DC;
}

HGDIOBJ APIENTRY NtGdiSelectBitmap(HDC Handle, HBITMAP Bitmap)
{
    HOST_CHECK(Handle == MEMORY_DC);
    if (Bitmap == IMAGE)
    {
        HOST_CHECK(!Selected);
        Selected = TRUE;
        return OLD_BITMAP;
    }
    HOST_CHECK_MSG(Bitmap == OLD_BITMAP && Selected, "the memory DC's own bitmap is not put back");
    Selected = FALSE;
    return IMAGE;
}

BOOL APIENTRY NtGdiBitBlt(HDC Target, INT TargetX, INT TargetY, INT Width, INT Height, HDC Source, INT SourceX,
                          INT SourceY, DWORD Rop, DWORD BackColor, FLONG Flags)
{
    HOST_CHECK(Target == TARGET_DC && Source == MEMORY_DC && Selected && LockDepth == 1);
    HOST_CHECK(TargetX == 0 && TargetY == 0 && Rop == SRCCOPY && BackColor == CLR_INVALID && Flags == 0);
    HOST_CHECK_MSG(ImageRefs == 0, "the image stays referenced while it is copied out");
    Blits++;
    BlitWidth = Width;
    BlitHeight = Height;
    BlitX = SourceX;
    BlitY = SourceY;
    return TRUE;
}

BOOL APIENTRY NtGdiDeleteObjectApp(HANDLE Object)
{
    HOST_CHECK(LockDepth == 1);
    if (Object == (HANDLE)MEMORY_DC)
    {
        HOST_CHECK_MSG(!Selected, "the memory DC is deleted with the image selected");
        DeletedDc++;
        return TRUE;
    }
    HOST_CHECK(Object == (HANDLE)IMAGE);
    DeletedImage++;
    return TRUE;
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

static PW32K_WINDOW_READ Head(VOID)
{
    HOST_CHECK(!IsListEmpty(&State.Reads));
    return CONTAINING_RECORD(State.Reads.Flink, W32K_WINDOW_READ, Link);
}

static NTSTATUS Answer(ULONGLONG Request, ULONG Width, ULONG Height, ULONG Pitch, BOOLEAN WithPixels)
{
    DWM_CHROME_COPY Copy;
    PEPROCESS Saved = CurrentProcess;
    NTSTATUS Status;

    RtlZeroMemory(&Copy, sizeof(Copy));
    Copy.Request = Request;
    Copy.Pixels = WithPixels ? (ULONGLONG)(ULONG_PTR)Pixels : 0;
    Copy.Pitch = Pitch;
    Copy.Width = Width;
    Copy.Height = Height;
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    Status = W32kDwmChromeRequest(&Copy);
    CurrentProcess = Saved;
    HOST_CHECK(LockDepth == 0 && DamageLocks == 0);
    return Status;
}

static VOID AnswerHead(VOID)
{
    AnswerStatus = Answer(Head()->Request, WIDTH, HEIGHT, SOURCE_PITCH, TRUE);
}

static VOID AnswerEmpty(VOID)
{
    AnswerStatus = Answer(Head()->Request, 0, 0, 0, FALSE);
}

static VOID AnswerOther(VOID)
{
    AnswerStatus = Answer(Head()->Request + 1, WIDTH, HEIGHT, SOURCE_PITCH, TRUE);
}

static VOID AnswerAndDestroy(VOID)
{
    AnswerHead();
    Alive = FALSE;
}

static VOID AnswerAndResize(VOID)
{
    AnswerHead();
    Window.WindowRect.right++;
}

static VOID DetachWhileWaiting(VOID)
{
    W32kEnterUserExclusive();
    W32kFailWindowReads(&State);
    W32kLeaveUser();
}

static VOID Reset(VOID)
{
    ULONG Index;

    HOST_CHECK(IsListEmpty(&State.Reads));
    HOST_CHECK(IsListEmpty(&State.ScreenReads));
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    Composed = TRUE;
    Shown = TRUE;
    Alive = TRUE;
    NcPolicy = 0;
    ImageFails = FALSE;
    Window.Style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    Window.ExStyle = WS_EX_WINDOWEDGE;
    Window.DisplayAffinity = WDA_NONE;
    Window.Parent = &DesktopWindow;
    Window.WindowRect.left = 100;
    Window.WindowRect.top = 200;
    Window.WindowRect.right = 100 + WIDTH;
    Window.WindowRect.bottom = 200 + HEIGHT;
    Window.ClientRect.left = 101;
    Window.ClientRect.top = 202;
    Window.ClientRect.right = 105;
    Window.ClientRect.bottom = 203;
    Wakes = 0;
    WaitCalls = 0;
    Blits = 0;
    DeletedDc = 0;
    DeletedImage = 0;
    EarlyStatus = STATUS_USER_APC;
    WaitHook = NULL;
    AnswerStatus = STATUS_UNSUCCESSFUL;
    for (Index = 0; Index < sizeof(Pixels); Index++)
        Pixels[Index] = (UCHAR)(Index * 7 + 3);
}

static BOOLEAN Print(BOOLEAN ClientOnly)
{
    BOOLEAN Printed;

    LockDepth = 1;
    Printed = W32kPrintComposedWindow(&Window, TARGET_DC, ClientOnly);
    HOST_CHECK(LockDepth == 1 && DamageLocks == 0);
    LockDepth = 0;
    HOST_CHECK_MSG(IsListEmpty(&State.Reads), "a read stays queued after its reader returns");
    return Printed;
}

static VOID CheckSkipped(const char *What)
{
    ULONG Allocations = HostPoolAllocations;

    HOST_CHECK_MSG(!Print(FALSE), "%s: the compositor is asked", What);
    HOST_CHECK_MSG(HostPoolAllocations == Allocations && Wakes == 0 && WaitCalls == 0, "%s: a read is queued", What);
}

static BOOLEAN ImageMatches(VOID)
{
    ULONG Row;

    for (Row = 0; Row < HEIGHT; Row++)
    {
        if (memcmp(ImageBits + Row * BITMAP_PITCH, Pixels + Row * SOURCE_PITCH, WIDTH * 4) != 0)
            return FALSE;
        if (ImageBits[Row * BITMAP_PITCH + WIDTH * 4] != 0xEE)
            return FALSE;
    }
    return TRUE;
}

static VOID TestSkipped(VOID)
{
    Reset();
    State.Compositor = NULL;
    CheckSkipped("no compositor");
    Reset();
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    CheckSkipped("the compositor itself");
    Reset();
    Composed = FALSE;
    CheckSkipped("a window that is not composed");
    Reset();
    Shown = FALSE;
    CheckSkipped("a hidden window");
    Reset();
    Window.Style |= WS_MINIMIZE;
    CheckSkipped("a minimized window");
    Reset();
    Window.Style = WS_POPUP | WS_VISIBLE;
    CheckSkipped("a window without a caption");
    Reset();
    Window.Style |= WS_CHILD;
    CheckSkipped("a child window");
    Reset();
    Window.Parent = &Window;
    CheckSkipped("an owned window under another parent");
    Reset();
    NcPolicy = DWM_NC_RENDERING_DISABLED;
    CheckSkipped("a window whose frame the compositor does not draw");
    Reset();
    Window.DisplayAffinity = WDA_MONITOR;
    CheckSkipped("a window excluded from capture");
    Reset();
    Window.WindowRect.right = Window.WindowRect.left;
    CheckSkipped("an empty window");
    Reset();
    Window.WindowRect.left = 0;
    Window.WindowRect.right = MAXLONG;
    Window.WindowRect.top = 0;
    Window.WindowRect.bottom = 2;
    CheckSkipped("an image past 4 GB");
    Reset();
    State.NextReadRequest = MAXULONGLONG;
    CheckSkipped("an exhausted request number");
    State.NextReadRequest = 0;
}

static VOID TestPrinted(VOID)
{
    ULONG Allocations;
    ULONG Frees;

    Reset();
    Allocations = HostPoolAllocations;
    Frees = HostPoolFrees;
    WaitHook = AnswerHead;
    HOST_CHECK_MSG(Print(FALSE), "the composed image is not printed");
    HOST_CHECK(AnswerStatus == STATUS_SUCCESS && WaitCalls == 1);
    HOST_CHECK_MSG(Wakes == 1, "the compositor is woken %lu times for one read", (unsigned long)Wakes);
    HOST_CHECK_MSG(ImageMatches(), "the compositor's rows are not copied row by row");
    HOST_CHECK(Blits == 1 && BlitWidth == WIDTH && BlitHeight == HEIGHT && BlitX == 0 && BlitY == 0);
    HOST_CHECK(DeletedDc == 1 && DeletedImage == 1 && !Selected && ImageRefs == 0);
    HOST_CHECK_MSG(HostPoolAllocations - Allocations == HostPoolFrees - Frees, "the read leaks");
    HOST_CHECK(State.NextReadRequest == 1);

    Reset();
    WaitHook = AnswerHead;
    HOST_CHECK(Print(TRUE));
    HOST_CHECK_MSG(BlitWidth == 4 && BlitHeight == 1 && BlitX == 1 && BlitY == 2, "the client area is not the one copied");
    HOST_CHECK(State.NextReadRequest == 2);

    Reset();
    WaitHook = AnswerHead;
    ImageFails = TRUE;
    HOST_CHECK(!Print(FALSE) && Blits == 0 && DeletedImage == 0);
}

static VOID TestRefused(VOID)
{
    ULONG Allocations;

    Reset();
    WaitHook = AnswerEmpty;
    HOST_CHECK_MSG(!Print(FALSE), "an empty answer prints");
    HOST_CHECK(AnswerStatus == STATUS_INVALID_PARAMETER && Blits == 0);

    Reset();
    WaitHook = AnswerOther;
    HOST_CHECK(!Print(FALSE));
    HOST_CHECK_MSG(AnswerStatus == STATUS_NOT_FOUND, "an answer for another read completes this one");
    HOST_CHECK(Blits == 0);

    Reset();
    WaitHook = AnswerAndDestroy;
    HOST_CHECK_MSG(!Print(FALSE) && Blits == 0, "a window destroyed while it was rendered is printed");
    Reset();
    WaitHook = AnswerAndResize;
    HOST_CHECK_MSG(!Print(FALSE) && Blits == 0, "an image of the old size is printed");

    Reset();
    Allocations = HostPoolAllocations - HostPoolFrees;
    HOST_CHECK_MSG(!Print(FALSE), "a read ended by its thread prints");
    HOST_CHECK(WaitCalls == 1 && Blits == 0);
    HOST_CHECK_MSG(Wakes == 1, "the compositor is woken for a read that left");
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);

    Reset();
    WaitHook = DetachWhileWaiting;
    HOST_CHECK_MSG(!Print(FALSE) && Blits == 0, "a read survives the compositor's exit");
    HOST_CHECK(WaitCalls == 1);
}

static VOID TestQueue(VOID)
{
    W32K_WINDOW_READ First;
    DWM_FRAME_HEADER Frame;
    NTSTATUS Status;

    Reset();
    RtlZeroMemory(&Frame, sizeof(Frame));
    LockDepth = 1;
    W32kFillFrameRead(&State, &Frame);
    LockDepth = 0;
    HOST_CHECK(Frame.ChromeRequest == 0 && Frame.ChromeWindow == 0);

    RtlZeroMemory(&First, sizeof(First));
    First.Request = 77;
    First.Window = (HWND)(ULONG_PTR)0x4444;
    First.Width = WIDTH;
    First.Height = HEIGHT;
    First.Pitch = WIDTH * 4;
    First.Bits = ImageBits;
    KeInitializeEvent(&First.Done, NotificationEvent, FALSE);
    InsertTailList(&State.Reads, &First.Link);
    LockDepth = 1;
    W32kFillFrameRead(&State, &Frame);
    LockDepth = 0;
    HOST_CHECK_MSG(Frame.ChromeRequest == 77 && Frame.ChromeWindow == 0x4444, "the frame does not name the oldest read");

    Status = Answer(77, WIDTH, HEIGHT, SOURCE_PITCH, TRUE);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK(Status == STATUS_SUCCESS && First.Ready && First.Done.Header.SignalState != 0);
    HOST_CHECK_MSG(Wakes == 0, "the compositor is woken with no read left");
    HOST_CHECK(IsListEmpty(&State.Reads) && First.Link.Flink == &First.Link);

    RtlZeroMemory(&First, sizeof(First));
    First.Request = 78;
    First.Width = WIDTH;
    First.Height = HEIGHT;
    First.Pitch = WIDTH * 4;
    First.Bits = ImageBits;
    KeInitializeEvent(&First.Done, NotificationEvent, FALSE);
    InsertTailList(&State.Reads, &First.Link);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    {
        DWM_CHROME_COPY Copy;

        RtlZeroMemory(&Copy, sizeof(Copy));
        Copy.Request = 78;
        HOST_CHECK_MSG(W32kDwmChromeRequest(&Copy) == STATUS_ACCESS_DENIED, "another process answers a read");
        HOST_CHECK(!First.Ready && First.Done.Header.SignalState == 0);
    }
    HOST_CHECK(Answer(78, WIDTH, HEIGHT, WIDTH * 4 - 1, TRUE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK_MSG(!First.Ready && First.Done.Header.SignalState != 0 && IsListEmpty(&State.Reads),
                   "a short pitch is accepted or leaves the read waiting");

    State.Compositor = NULL;
    HOST_CHECK(Answer(78, WIDTH, HEIGHT, SOURCE_PITCH, TRUE) == STATUS_ACCESS_DENIED);
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(Answer(78, WIDTH, HEIGHT, SOURCE_PITCH, TRUE) == STATUS_NOT_FOUND);
}

static PW32K_WINDOW_READ Queued;

static VOID AnswerQueuedThenOwn(VOID)
{
    HOST_CHECK(Head() == Queued);
    HOST_CHECK(Answer(Queued->Request, WIDTH, HEIGHT, SOURCE_PITCH, TRUE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Wakes == 2, "the compositor is not woken for the next read");
    AnswerHead();
}

static VOID TestOrder(VOID)
{
    W32K_WINDOW_READ First;
    UCHAR Bits[WIDTH * 4 * HEIGHT];

    Reset();
    RtlZeroMemory(&First, sizeof(First));
    First.Request = 500;
    First.Width = WIDTH;
    First.Height = HEIGHT;
    First.Pitch = WIDTH * 4;
    First.Bits = Bits;
    KeInitializeEvent(&First.Done, NotificationEvent, FALSE);
    InsertTailList(&State.Reads, &First.Link);
    Queued = &First;
    WaitHook = AnswerQueuedThenOwn;
    HOST_CHECK(Print(FALSE));
    HOST_CHECK(First.Ready && AnswerStatus == STATUS_SUCCESS && Blits == 1);
    HOST_CHECK_MSG(memcmp(Bits, Pixels, WIDTH * 4) == 0, "the oldest read does not get its rows");
}

static PW32K_SCREEN_READ ScreenHead(VOID)
{
    HOST_CHECK(!IsListEmpty(&State.ScreenReads));
    return CONTAINING_RECORD(State.ScreenReads.Flink, W32K_SCREEN_READ, Link);
}

static VOID ReadScreen(HDC Source)
{
    W32kPrepareScreenRead(Source, &Hidden);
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

static VOID ReportMirror(BOOLEAN Mirror, ULONG Served)
{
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
    State.NextScreenRead = 0;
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
    State.NextScreenRead = 0xFFFFFFFE;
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
    HOST_CHECK_MSG(State.CaptureStamp == 2 && !State.MirrorCurrent, "a new affinity leaves the old copy current");
    HOST_CHECK_MSG(WindowDamages == 1 && LastDamage.left == Window.WindowRect.left &&
                   LastDamage.bottom == Window.WindowRect.bottom, "a new affinity does not compose the window again");
    FrameLeavesOut(TRUE);
    HOST_CHECK(State.LeavesOut && State.ScreenMirror && CopyDrops == 0);
    State.MirrorCurrent = TRUE;
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "an excluded window is readable before the copy leaves it out");
    W32kScreenCopyStored(1);
    ReadScreen(SCREEN_DC);
    HOST_CHECK_MSG(HidesWindow(), "an old copy counts as one without the window");
    W32kScreenCopyStored(2);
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
    InitializeListHead(&State.Reads);
    InitializeListHead(&State.ScreenReads);
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    Window.Header.Handle = (HANDLE)0x1002;
    TestSkipped();
    TestPrinted();
    TestRefused();
    TestQueue();
    InitializeListHead(&DesktopWindow.Children);
    TestProtected();
    InitializeListHead(&DesktopWindow.Children);
    TestOrder();
    TestScreenReads();
    return HOST_CHECK_DONE();
}
