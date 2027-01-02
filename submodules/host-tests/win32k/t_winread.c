/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window pictures the compositor draws for PrintWindow and for reads of a window DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/draw.h"

static ULONGLONG Clock;

#undef KeQueryInterruptTime
#define KeQueryInterruptTime() Clock

#define NtGdiDeleteObjectApp HostDeleteRegion
#include "subsystems/win/win32k/win32kbase/region.c"
#undef NtGdiDeleteObjectApp
#include "subsystems/win/win32k/win32kfull/winread.c"
#include <hostrt.h>
#include "unscaled.h"
#include <string.h>
#include "flipcalls.h"

#define TARGET_DC ((HDC)(ULONG_PTR)0x3004)
#define MEMORY_DC ((HDC)(ULONG_PTR)0x3008)
#define IMAGE ((HBITMAP)(ULONG_PTR)0x300C)
#define OLD_BITMAP ((HBITMAP)(ULONG_PTR)0x3010)
#define CLIENT_DC ((HDC)(ULONG_PTR)0x3014)
#define CHILD_DC ((HDC)(ULONG_PTR)0x301C)
#define WINDOW_DC ((HDC)(ULONG_PTR)0x3018)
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
static W32K_WINDOW DesktopWindow, Window, Child;
static W32K_REDIRECTION Redirection, ChildFrame;
static W32K_SURFACE Backing;
static ULONG BackingBits[WIDTH * HEIGHT];
static RECTL FrameArea, ChildArea;
static LONG ChildVisible;
static BOOLEAN Held;
static BOOLEAN RegionFails;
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
static W32K_DC TargetDc;
static LONG DcLocks, DcReferences;
static ULONG GotDcs, ReleasedDcs;
static LONG Marked;
static ULONG Drawn;
static RECTL DrawnRect;
static ULONG AnswerPixels;

PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    HOST_CHECK(LockDepth == 1);
    return Alive && Handle == W32kWindowHandle(&Window) ? &Window : NULL;
}

BOOLEAN W32kHasLayer(PW32K_WINDOW Target) { HOST_CHECK(Target != NULL); return FALSE; }
PW32K_WINDOW W32kRedirectionHolder(PW32K_WINDOW Target) { return W32kRedirectionTopLevel(Target); }

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Target)
{
    HOST_CHECK(LockDepth == 1 && (Target == &Child || Target == &Window));
    return &Window;
}

PW32K_WINDOW W32kWindowOfDc(HDC Handle, PBOOLEAN Whole)
{
    HOST_CHECK(LockDepth == 1);
    *Whole = Handle == WINDOW_DC;
    if (Handle == CHILD_DC)
        return &Child;
    return Alive && (Handle == WINDOW_DC || Handle == CLIENT_DC) ? &Window : NULL;
}

BOOLEAN W32kCompositionHeld(PW32K_WINDOW Desktop)
{
    HOST_CHECK(Desktop == &DesktopWindow && LockDepth == 1);
    return Held;
}

BOOLEAN W32kHasDxContent(PW32K_REDIRECTION Target)
{
    return Target->Dx.GlobalShare != 0 && Target->Dx.PublishedUpdateId != 0;
}

VOID W32kDxDrawnArea(PW32K_REDIRECTION Target, PW32K_WINDOW TopLevel, PRECTL Area)
{
    HOST_CHECK(TopLevel == &Window);
    *Area = Target == &ChildFrame ? ChildArea : FrameArea;
}

PW32K_REDIRECTION W32kNextChildFrame(PW32K_WINDOW TopLevel, PW32K_REDIRECTION Previous)
{
    HOST_CHECK(TopLevel == &Window && (Previous == NULL || Previous == &ChildFrame));
    return Previous == NULL && ChildFrame.Dx.GlobalShare != 0 ? &ChildFrame : NULL;
}

BOOLEAN W32kHasComposedFrame(PW32K_WINDOW Target) { return (Target->Style & WS_CAPTION) == WS_CAPTION && NcPolicy == 0; }

BOOLEAN W32kIsPixelInFrame(PW32K_WINDOW Target, const POINT *Pixel)
{
    HOST_CHECK(Target == &Window && LockDepth == 1);
    return Pixel->x < 1 || Pixel->x >= 5 || Pixel->y < 2 || Pixel->y >= 3;
}


BOOLEAN W32kGetWindowFrameRegion(PW32K_WINDOW Target, PW32K_RGN Region)
{
    RECT Client;

    HOST_CHECK((Target == &Child || Target == &Window) && LockDepth == 1);
    W32kRgnInitialize(Region);
    if (Target == &Child)
    {
        Client.left = Window.WindowRect.left + ChildVisible;
        Client.top = Window.WindowRect.top;
        Client.right = Client.left + 2;
        Client.bottom = Client.top + 1;
    }
    else
    {
        Client = Window.ClientRect;
    }
    W32kRgnSetRect(Region, Client.left, Client.top, Client.right, Client.bottom);
    return TRUE;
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

BOOLEAN NTAPI W32kDeleteGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Type);
    HOST_CHECK_MSG(FALSE, "a region object is deleted");
    return FALSE;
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
    HOST_CHECK(Rect == NULL);
    Wakes++;
}

BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW TopLevel)
{
    HOST_CHECK(TopLevel == &Window && LockDepth == 1);
    return Composed;
}

BOOLEAN W32kIsLayeredWithoutPicture(PW32K_WINDOW Target) { HOST_CHECK(Target != NULL); return FALSE; }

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

BOOLEAN W32kIsFrameMerged(const W32K_DX_SURFACE *Dx)
{
    return Dx->PublishedUpdateId != 0 && Dx->MergedUpdateId == Dx->PublishedUpdateId;
}

VOID W32kSetDirectPresents(PW32K_REDIRECTION Target, LONG Presents)
{
    HOST_CHECK(LockDepth == 1 && Presents > 0);
    Marked = Presents;
    Target->Dx.DirectPresents = Presents;
    Target->Dx.DirectWriter = NULL;
}

VOID W32kCompositionSurfaceDrawn(SURFOBJ *Surface, const RECTL *Rect)
{
    HOST_CHECK(Surface == &Backing.SurfObj && LockDepth == 1);
    Drawn++;
    DrawnRect = *Rect;
}

PW32K_DC W32kReferenceDc(HDC Handle)
{
    if (Handle == TARGET_DC)
        return NULL;
    DcReferences++;
    return &TargetDc;
}

PW32K_DC W32kLockDcQuiet(HDC Handle)
{
    HOST_CHECK_MSG(LockDepth == 1 && DcLocks == 0, "a DC is locked before the user lock");
    UNREFERENCED_PARAMETER(Handle);
    DcLocks++;
    return &TargetDc;
}

VOID W32kUnlockDc(PW32K_DC Dc)
{
    HOST_CHECK(Dc == &TargetDc && DcLocks == 1);
    DcLocks--;
}

const W32K_RGN *W32kDcClipRegion(PW32K_DC Dc) { return &Dc->Vis; }

BOOLEAN W32kDcReadAttr(PW32K_DC Dc, PW32K_DC_ATTR Attr)
{
    UNREFERENCED_PARAMETER(Dc);
    RtlZeroMemory(Attr, sizeof(*Attr));
    Attr->MapMode = MM_TEXT;
    Attr->GraphicsMode = GM_COMPATIBLE;
    return TRUE;
}

VOID W32kDcLogicalToDevice(const W32K_DC_ATTR *Attr, const XFORM *World, POINT *Points, ULONG Count)
{
    UNREFERENCED_PARAMETER(Attr);
    UNREFERENCED_PARAMETER(World);
    UNREFERENCED_PARAMETER(Points);
    HOST_CHECK(Count == 4);
}

HDC W32kGetDcEx(PW32K_WINDOW Target, HRGN Region, ULONG Flags)
{
    HOST_CHECK(Target == &Window && Region == NULL && (Flags & DCX_CACHE) && LockDepth == 1);
    GotDcs++;
    return CLIENT_DC;
}

BOOLEAN W32kReleaseDc(HDC Handle, BOOLEAN EndPaint)
{
    HOST_CHECK(Handle == CLIENT_DC && !EndPaint && LockDepth == 1);
    ReleasedDcs++;
    return TRUE;
}

DWORD APIENTRY NtGdiSetLayout(HDC Handle, LONG WidthOfDc, DWORD Layout)
{
    HOST_CHECK(Handle == MEMORY_DC && WidthOfDc == -1 && Layout == LAYOUT_RTL && Selected);
    return 0;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    if (Object == &TargetDc)
    {
        HOST_CHECK(DcReferences == 1);
        DcReferences--;
        return;
    }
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
    Redirection.Width++;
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
    LockDepth = 1;
    W32kFailWindowReads(&State);
    LockDepth = 0;
    State.Damaged = FALSE;
    Held = FALSE;
    RegionFails = FALSE;
    RtlZeroMemory(&Redirection, sizeof(Redirection));
    RtlZeroMemory(&ChildFrame, sizeof(ChildFrame));
    ChildFrame.Window = &Child;
    ChildFrame.Child = TRUE;
    ChildVisible = 0;
    Redirection.Window = &Window;
    Redirection.Surface = &Backing;
    Redirection.Width = WIDTH;
    Redirection.Height = HEIGHT;
    Window.Redirection = &Redirection;
    InitializeListHead(&Window.Children);
    Backing.SurfObj.iBitmapFormat = BMF_32BPP;
    Backing.SurfObj.pvScan0 = BackingBits;
    Backing.SurfObj.lDelta = WIDTH * 4;
    Backing.SurfObj.sizlBitmap.cx = WIDTH;
    Backing.SurfObj.sizlBitmap.cy = HEIGHT;
    for (Index = 0; Index < WIDTH * HEIGHT; Index++)
        BackingBits[Index] = 0x00102030 + Index;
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
    Marked = 0;
    Drawn = 0;
    State.FrameSeen = FALSE;
    TargetDc.Redirection = &Backing;
    TargetDc.Origin.x = 1;
    TargetDc.Origin.y = 2;
    W32kRgnFree(&TargetDc.Vis);
    W32kRgnSetRect(&TargetDc.Vis, 1, 2, 5, 3);
    Blits = 0;
    DeletedDc = 0;
    DeletedImage = 0;
    EarlyStatus = STATUS_USER_APC;
    WaitHook = NULL;
    AnswerStatus = STATUS_UNSUCCESSFUL;
    for (Index = 0; Index < sizeof(Pixels); Index++)
        Pixels[Index] = (Index & 3) == 3 ? 255 : (UCHAR)(Index * 7 + 3);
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
    Window.Style |= WS_CHILD;
    CheckSkipped("a child window");
    Reset();
    Window.Parent = &Window;
    CheckSkipped("an owned window under another parent");
    Reset();
    Window.Redirection = NULL;
    CheckSkipped("a window the compositor does not know");
    Reset();
    Held = TRUE;
    CheckSkipped("a held composition");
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

typedef struct _HOST_PICTURE
{
    W32K_WINDOW_PICTURE Picture;
    ULONG More[WIDTH * HEIGHT];
} HOST_PICTURE;

static VOID QueueRead(PW32K_WINDOW_READ Read, HOST_PICTURE *Holder, ULONGLONG Request)
{
    RtlZeroMemory(Read, sizeof(*Read));
    RtlZeroMemory(Holder, sizeof(*Holder));
    Holder->Picture.References = 2;
    Holder->Picture.Window = (HWND)(ULONG_PTR)0x4444;
    Holder->Picture.Width = WIDTH;
    Holder->Picture.Height = HEIGHT;
    Holder->Picture.Content = DWM_READ_CLIENT;
    Read->Request = Request;
    Read->Picture = &Holder->Picture;
    KeInitializeEvent(&Read->Done, NotificationEvent, FALSE);
    InsertTailList(&State.Reads, &Read->Link);
}

static VOID TestQueue(VOID)
{
    HOST_PICTURE Holder;
    W32K_WINDOW_READ First;
    DWM_FRAME_HEADER Frame;
    DWM_CHROME_COPY Copy;

    Reset();
    RtlZeroMemory(&Frame, sizeof(Frame));
    LockDepth = 1;
    W32kFillFrameRead(&State, &Frame);
    LockDepth = 0;
    HOST_CHECK(Frame.ChromeRequest == 0 && Frame.ChromeWindow == 0 && Frame.ChromeContent == 0);

    QueueRead(&First, &Holder, 77);
    LockDepth = 1;
    W32kFillFrameRead(&State, &Frame);
    LockDepth = 0;
    HOST_CHECK_MSG(Frame.ChromeRequest == 77 && Frame.ChromeWindow == 0x4444, "the frame does not name the oldest read");
    HOST_CHECK_MSG(Frame.ChromeContent == DWM_READ_CLIENT, "the frame does not say which parts the read wants");

    HOST_CHECK(Answer(77, WIDTH, HEIGHT, SOURCE_PITCH, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(First.Ready && First.Done.Header.SignalState != 0);
    HOST_CHECK_MSG(Wakes == 0, "the compositor is woken with no read left");
    HOST_CHECK(IsListEmpty(&State.Reads) && First.Link.Flink == &First.Link);
    HOST_CHECK_MSG(State.KeptPicture == NULL, "the picture of a window that is gone is kept");

    QueueRead(&First, &Holder, 78);
    RtlZeroMemory(&Copy, sizeof(Copy));
    Copy.Request = 78;
    HOST_CHECK_MSG(W32kDwmChromeRequest(&Copy) == STATUS_ACCESS_DENIED, "another process answers a read");
    HOST_CHECK(!First.Ready && First.Done.Header.SignalState == 0);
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
    HOST_PICTURE Holder;
    W32K_WINDOW_READ First;

    Reset();
    QueueRead(&First, &Holder, 500);
    Queued = &First;
    WaitHook = AnswerQueuedThenOwn;
    HOST_CHECK(Print(FALSE));
    HOST_CHECK(First.Ready && AnswerStatus == STATUS_SUCCESS && Blits == 1);
    HOST_CHECK_MSG(memcmp(Holder.Picture.Pixels, Pixels, WIDTH * 4) == 0, "the oldest read does not get its rows");
}

static W32K_CAPTURE Capture;

static BOOLEAN ReadDc(HDC Source, const POINT *Pixel)
{
    RtlZeroMemory(&Capture, sizeof(Capture));
    W32kReadWindowPicture(Source, Pixel, &Capture);
    HOST_CHECK(LockDepth == 0 && DamageLocks == 0 && IsListEmpty(&State.Reads));
    HOST_CHECK((Capture.Picture != NULL) == (Capture.Backing != NULL));
    return Capture.Picture != NULL;
}

static VOID CheckNotAsked(const char *What, HDC Source, const POINT *Pixel)
{
    ULONG Allocations = HostPoolAllocations;

    WaitCalls = 0;
    HOST_CHECK_MSG(!ReadDc(Source, Pixel), "%s: the read gets a picture", What);
    HOST_CHECK_MSG(WaitCalls == 0 && HostPoolAllocations == Allocations, "%s: the compositor is asked", What);
    W32kEndPictureRead(&Capture);
}

static VOID CheckAsked(const char *What, HDC Source, const POINT *Pixel, ULONG Content, ULONG Waits)
{
    WaitCalls = 0;
    WaitHook = AnswerHead;
    HOST_CHECK_MSG(ReadDc(Source, Pixel), "%s: the read gets no picture", What);
    HOST_CHECK_MSG(WaitCalls == Waits, "%s: the compositor is asked %lu times", What, (unsigned long)WaitCalls);
    if (Capture.Picture != NULL)
        HOST_CHECK_MSG(Capture.Picture->Content == Content, "%s: content %lx", What, (unsigned long)Capture.Picture->Content);
    W32kEndPictureRead(&Capture);
}

static VOID FrameBuilt(BOOLEAN Dirty)
{
    LockDepth = 1;
    W32kPictureFrameBuilt(&State, Dirty);
    LockDepth = 0;
}

static VOID PublishFrame(PW32K_REDIRECTION Target, ULONG Flags)
{
    Target->Dx.GlobalShare = 1;
    Target->Dx.Generation = 1;
    Target->Dx.PublishedUpdateId++;
    Target->Dx.IssuedUpdateId = Target->Dx.PublishedUpdateId;
    Target->Dx.Flags = Flags;
}

static VOID ProtectThenAnswer(VOID)
{
    AnswerHead();
    Window.DisplayAffinity = WDA_MONITOR;
}

static const POINT InCaption = { 2, 0 }, InClient = { 2, 2 };

static VOID TestFrameReads(VOID)
{
    LONG Outstanding;

    Reset();
    Outstanding = HostPoolAllocations - HostPoolFrees;
    CheckAsked("a window DC", WINDOW_DC, NULL, 0, 1);
    CheckAsked("a second read", WINDOW_DC, NULL, 0, 0);
    CheckAsked("a caption pixel", WINDOW_DC, &InCaption, 0, 0);
    CheckNotAsked("a client pixel", WINDOW_DC, &InClient);
    CheckNotAsked("a client DC", CLIENT_DC, NULL);
    CheckNotAsked("the DC of a child window", CHILD_DC, NULL);
    CheckNotAsked("a memory DC", MEMORY_DC, NULL);
    State.Damaged = TRUE;
    CheckAsked("a read with a change waiting", WINDOW_DC, NULL, 0, 1);
    State.Damaged = FALSE;
    FrameBuilt(FALSE);
    CheckAsked("a read after an unchanged frame", WINDOW_DC, NULL, 0, 0);
    FrameBuilt(TRUE);
    HOST_CHECK_MSG(State.KeptPicture == NULL, "a picture of a frame alone outlives a changed frame");
    CheckAsked("a read after a changed frame", WINDOW_DC, NULL, 0, 1);
    LockDepth = 1;
    W32kDropPicture(&State, &Child);
    HOST_CHECK(State.KeptPicture != NULL);
    W32kDropPicture(&State, &Window);
    LockDepth = 0;
    HOST_CHECK_MSG(State.KeptPicture == NULL && HostPoolAllocations - HostPoolFrees == Outstanding, "a picture leaks");

    Reset();
    NcPolicy = DWM_NC_RENDERING_DISABLED;
    CheckNotAsked("a frame the program draws", WINDOW_DC, NULL);
    Reset();
    Window.Style = WS_POPUP | WS_VISIBLE;
    CheckNotAsked("a window without a caption", WINDOW_DC, NULL);
    Reset();
    Window.DisplayAffinity = WDA_EXCLUDEFROMCAPTURE;
    CheckNotAsked("a window excluded from capture", WINDOW_DC, NULL);
    Reset();
    Held = TRUE;
    CheckNotAsked("a held composition", WINDOW_DC, NULL);
    Reset();
    Redirection.Surface = NULL;
    CheckNotAsked("a window without a bitmap", WINDOW_DC, NULL);

    Reset();
    Outstanding = HostPoolAllocations - HostPoolFrees;
    WaitHook = ProtectThenAnswer;
    HOST_CHECK_MSG(!ReadDc(WINDOW_DC, NULL), "a window protected while it was drawn is read");
    W32kEndPictureRead(&Capture);
    LockDepth = 1;
    W32kDropPicture(&State, &Window);
    LockDepth = 0;
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    Reset();
    WaitHook = AnswerAndDestroy;
    HOST_CHECK_MSG(!ReadDc(WINDOW_DC, NULL), "a window destroyed while it was drawn is read");
    W32kEndPictureRead(&Capture);
    Reset();
    Outstanding = HostPoolAllocations - HostPoolFrees;
    WaitHook = DetachWhileWaiting;
    HOST_CHECK_MSG(!ReadDc(WINDOW_DC, NULL) && WaitCalls == 1, "a read survives the compositor's exit");
    W32kEndPictureRead(&Capture);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID TestClientFrames(VOID)
{
    const RECTL Client = { 1, 2, 5, 3 };
    LIST_ENTRY *ChildLink = &Child.SiblingLink;

    Reset();
    FrameArea = Client;
    PublishFrame(&Redirection, DWM_DX_PUBLISH_FLIP);
    CheckNotAsked("a flip model frame", CLIENT_DC, NULL);
    PublishFrame(&Redirection, 0);
    CheckAsked("a frame that GDI can read", CLIENT_DC, NULL, DWM_READ_CLIENT, 1);
    CheckAsked("the frame of the parent", CHILD_DC, NULL, DWM_READ_CLIENT, 0);
    State.Damaged = TRUE;
    CheckAsked("a pixel inside an unchanged frame", CLIENT_DC, &InClient, DWM_READ_CLIENT, 0);
    FrameBuilt(TRUE);
    CheckAsked("a pixel of a frame that goes on being read", CLIENT_DC, &InClient, DWM_READ_CLIENT, 0);
    CheckAsked("a caption pixel beside an unchanged frame", WINDOW_DC, &InCaption, 0, 1);
    PublishFrame(&Redirection, 0);
    CheckAsked("a pixel of a new frame", CLIENT_DC, &InClient, DWM_READ_CLIENT, 1);
    PublishFrame(&Redirection, DWM_DX_PUBLISH_PREMULTIPLIED);
    CheckAsked("a frame with alpha", CLIENT_DC, &InClient, DWM_READ_CLIENT, 1);
    CheckAsked("a frame with alpha over a change", CLIENT_DC, &InClient, DWM_READ_CLIENT, 1);
    Clock += 1000 * 10000ULL + 1;
    FrameBuilt(TRUE);
    HOST_CHECK_MSG(State.KeptPicture == NULL, "a picture nobody reads is kept");

    Reset();
    PublishFrame(&Redirection, 0);
    Child.Style = WS_CHILD | WS_VISIBLE;
    Child.WindowRect.left = 102;
    Child.WindowRect.top = 202;
    Child.WindowRect.right = 103;
    Child.WindowRect.bottom = 203;
    InsertTailList(&Window.Children, ChildLink);
    WaitHook = AnswerHead;
    HOST_CHECK(ReadDc(CLIENT_DC, NULL));
    HOST_CHECK_MSG(Capture.Covered.Count == 1 && Capture.Covered.Extents.left == 2 && Capture.Covered.Extents.top == 2 &&
                   Capture.Covered.Extents.right == 3, "the child window above the frame is not left as it is");
    HOST_CHECK_MSG(W32kCapturedPixel(&Capture, &Backing.SurfObj, &InClient) ==
                   RGB(0x10, 0x20, 0x30 + 2 * WIDTH + 2), "the frame covers the child window");
    W32kEndPictureRead(&Capture);
    RegionFails = TRUE;
    HOST_CHECK_MSG(!ReadDc(CLIENT_DC, NULL), "a read without the region of the child windows shows the frame over them");
    W32kEndPictureRead(&Capture);

    Reset();
    ChildArea = Client;
    PublishFrame(&ChildFrame, 0);
    CheckAsked("the frame of a child window", CLIENT_DC, NULL, DWM_READ_CHILDREN, 1);
    CheckAsked("the same frame", CLIENT_DC, NULL, DWM_READ_CHILDREN, 0);
    State.Damaged = TRUE;
    CheckAsked("a pixel inside it", CLIENT_DC, &InClient, DWM_READ_CHILDREN, 0);
    ChildVisible = 1;
    CheckAsked("a child frame that shows another part", CLIENT_DC, &InClient, DWM_READ_CHILDREN, 1);
    PublishFrame(&ChildFrame, 0);
    CheckAsked("a new child frame", CLIENT_DC, &InClient, DWM_READ_CHILDREN, 1);
}

static const RECT WholeClient = { 0, 0, 4, 1 }, OnePixel = { 1, 0, 2, 1 }, Outside = { 0, 1, 4, 2 };

static VOID DrawOver(const RECT *Bounds)
{
    LONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PW32K_WINDOW_PICTURE Kept = State.KeptPicture;

    WaitCalls = 0;
    W32kMergeFramesUnder(CLIENT_DC, Bounds);
    HOST_CHECK(LockDepth == 0 && DcLocks == 0 && DcReferences == 0 && IsListEmpty(&State.Reads));
    if (Kept == NULL && State.KeptPicture == NULL)
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "a merge leaks");
}

static VOID CheckNotMerged(const char *What, const RECT *Bounds)
{
    DrawOver(Bounds);
    HOST_CHECK_MSG(WaitCalls == 0 && Drawn == 0 && Redirection.Dx.MergedUpdateId == 0, "%s merges the frame", What);
}

static VOID PublishReadable(PW32K_REDIRECTION Target)
{
    PublishFrame(Target, 0);
    State.FrameSeen = TRUE;
    WaitHook = AnswerHead;
}

static VOID PublishThenAnswer(VOID)
{
    if (WaitCalls == 1)
        PublishFrame(&Redirection, 0);
    AnswerHead();
}

static VOID DrawBelowThenAnswer(VOID)
{
    AnswerHead();
    if (WaitCalls == 1)
    {
        State.Merges++;
        Redirection.Dx.MergedUpdateId = Redirection.Dx.PublishedUpdateId;
    }
}

static VOID TestMerge(VOID)
{
    const RECTL Client = { 1, 2, 5, 3 };
    LONG Index;

    FrameArea = Client;
    Reset();
    PublishFrame(&Redirection, 0);
    CheckNotMerged("a session without frames", &WholeClient);
    Reset();
    PublishReadable(&Redirection);
    CheckNotMerged("a drawing below the frame", &Outside);
    TargetDc.Redirection = NULL;
    CheckNotMerged("a drawing on the screen", &WholeClient);
    TargetDc.Redirection = &Backing;
    W32kRgnFree(&TargetDc.Vis);
    CheckNotMerged("a clipped drawing", &WholeClient);
    HOST_CHECK(Marked == 0);
    Reset();
    PublishReadable(&Redirection);
    Redirection.Dx.Flags = DWM_DX_PUBLISH_FLIP;
    CheckNotMerged("a drawing over a flip model frame", &WholeClient);

    Reset();
    PublishReadable(&Redirection);
    DrawOver(&WholeClient);
    HOST_CHECK_MSG(WaitCalls == 1 && Redirection.Dx.MergedUpdateId == 1, "the frame below a drawing is not merged");
    HOST_CHECK(Marked == DWM_DX_DIRECT_PRESENTS && Redirection.Dx.DirectLinger == DWM_DX_DIRECT_PRESENTS);
    HOST_CHECK(Drawn == 1 && DrawnRect.left == 1 && DrawnRect.top == 2 && DrawnRect.right == 5 && DrawnRect.bottom == 3);
    for (Index = 0; Index < WIDTH * HEIGHT; Index++)
    {
        ULONG Expected = Index >= 2 * WIDTH + 1 && Index < 2 * WIDTH + 5
                             ? *(PULONG)(Pixels + 2 * SOURCE_PITCH + (Index - 2 * WIDTH) * 4)
                             : 0x00102030 + (ULONG)Index;

        HOST_CHECK_MSG(BackingBits[Index] == Expected, "pixel %ld of the bitmap is %08lx", (long)Index,
                       (unsigned long)BackingBits[Index]);
    }
    HOST_CHECK_MSG(State.KeptPicture == NULL, "a picture with the merged frame is kept");
    BackingBits[2 * WIDTH + 2] = 0x00ABCDEF;
    DrawOver(&OnePixel);
    HOST_CHECK_MSG(WaitCalls == 0 && BackingBits[2 * WIDTH + 2] == 0x00ABCDEF, "a merged frame is merged again");
    CheckNotAsked("a merged frame", CLIENT_DC, NULL);

    PublishReadable(&Redirection);
    DrawOver(&OnePixel);
    HOST_CHECK_MSG(Marked == DWM_DX_DIRECT_REPEAT, "a program that draws over each frame keeps %ld presents", (long)Marked);
    Redirection.Dx.DirectPresents = 5;
    DrawOver(&OnePixel);
    HOST_CHECK(Redirection.Dx.DirectPresents == DWM_DX_DIRECT_REPEAT);
    Redirection.Dx.DirectPresents = 5;
    Redirection.Dx.DirectWriter = KeGetCurrentThread();
    DrawOver(&OnePixel);
    HOST_CHECK_MSG(Redirection.Dx.DirectPresents == 5 && Redirection.Dx.DirectWriter == NULL,
                   "the present itself counts as a drawing over the frame");

    Reset();
    PublishReadable(&Redirection);
    WaitHook = PublishThenAnswer;
    DrawOver(&OnePixel);
    HOST_CHECK_MSG(WaitCalls == 2 && Redirection.Dx.MergedUpdateId == 2, "a frame presented during the merge is lost");

    Reset();
    PublishReadable(&Redirection);
    WaitHook = AnswerAndResize;
    DrawOver(&OnePixel);
    HOST_CHECK_MSG(Drawn == 0 && Redirection.Dx.MergedUpdateId == 0, "a picture of the old size is merged");
    Reset();
    PublishReadable(&Redirection);
    WaitHook = DetachWhileWaiting;
    DrawOver(&OnePixel);
    HOST_CHECK(Drawn == 0 && Redirection.Dx.MergedUpdateId == 0);
    LockDepth = 1;
    W32kMergeFramesUnder(CLIENT_DC, &OnePixel);
    LockDepth = 0;
    HOST_CHECK(Drawn == 0);

    Reset();
    ChildArea = Client;
    ChildVisible = 1;
    ChildFrame.Window->WindowRect = Window.WindowRect;
    PublishReadable(&ChildFrame);
    ChildArea.top = 0;
    W32kRgnSetRect(&TargetDc.Vis, 0, 0, WIDTH, HEIGHT);
    TargetDc.Origin.x = TargetDc.Origin.y = 0;
    DrawOver(NULL);
    HOST_CHECK_MSG(ChildFrame.Dx.MergedUpdateId == 1 && Redirection.Dx.MergedUpdateId == 0 && Drawn == 1 &&
                   DrawnRect.left == 1 && DrawnRect.top == 0 && DrawnRect.right == 3 && DrawnRect.bottom == 1,
                   "the frame of a child window is not merged where it shows");

    Reset();
    PublishReadable(&Redirection);
    HOST_CHECK(ReadDc(CLIENT_DC, NULL));
    W32kEndPictureRead(&Capture);
    State.KeptPicture->Merges--;
    WaitCalls = 0;
    WaitHook = DrawBelowThenAnswer;
    HOST_CHECK_MSG(!ReadDc(CLIENT_DC, NULL) && WaitCalls == 1,
                   "a read shows a frame above the drawing that merged it meanwhile");
    W32kEndPictureRead(&Capture);

    Reset();
    State.FrameSeen = TRUE;
    GotDcs = ReleasedDcs = 0;
    W32kMergeFramesInWindow(W32kWindowHandle(&Window));
    HOST_CHECK(GotDcs == 1 && ReleasedDcs == 1 && LockDepth == 0);
}

static VOID TestPixels(VOID)
{
    PULONG Row = (PULONG)Pixels;
    SURFOBJ Copy = Backing.SurfObj;
    ULONG CopyBits[WIDTH * HEIGHT];
    POINT Pixel = { 0, 0 };

    Reset();
    BackingBits[0] = 0xFF204060;
    BackingBits[1] = 0x00204060;
    BackingBits[2] = 0x00FFFFFF;
    Row[0] = 0x00000000;
    Row[1] = 0xFF123456;
    Row[2] = 0x80402010;
    WaitHook = AnswerHead;
    HOST_CHECK(ReadDc(WINDOW_DC, NULL) && W32kIsPictureOf(&Capture, &Backing.SurfObj));
    HOST_CHECK_MSG(W32kCapturedPixel(&Capture, &Backing.SurfObj, &Pixel) == RGB(0x20, 0x40, 0x60),
                   "a transparent pixel hides the window's own");
    Pixel.x = 1;
    HOST_CHECK(W32kCapturedPixel(&Capture, &Backing.SurfObj, &Pixel) == RGB(0x12, 0x34, 0x56));
    Pixel.x = 2;
    HOST_CHECK_MSG(W32kCapturedPixel(&Capture, &Backing.SurfObj, &Pixel) == RGB(0xBF, 0x9F, 0x8F),
                   "a half transparent pixel is not blended");
    memcpy(CopyBits, BackingBits, sizeof(CopyBits));
    Copy.pvScan0 = CopyBits;
    W32kDrawCapturedPicture(&Capture, &Copy);
    HOST_CHECK(CopyBits[0] == 0xFF204060 && CopyBits[1] == 0xFF123456 && (CopyBits[2] & 0xFFFFFF) == 0xBF9F8F);
    HOST_CHECK_MSG(CopyBits[WIDTH] == *(PULONG)(Pixels + SOURCE_PITCH), "the rows of the picture are mixed up");
    HOST_CHECK(!W32kIsPictureOf(&Capture, &Copy));
    Backing.SurfObj.sizlBitmap.cx++;
    HOST_CHECK_MSG(!W32kIsPictureOf(&Capture, &Backing.SurfObj), "a picture of the old size is drawn over a new bitmap");
    W32kEndPictureRead(&Capture);
    HOST_CHECK(Capture.Picture == NULL && Capture.Backing == NULL);
}

int main(void)
{
    InitializeListHead(&State.Reads);
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    Window.Header.Handle = (HANDLE)0x1002;
    Child.Parent = &Window;
    TestSkipped();
    TestPrinted();
    TestRefused();
    TestQueue();
    TestOrder();
    TestFrameReads();
    TestClientFrames();
    TestMerge();
    TestPixels();
    Reset();
    return HOST_CHECK_DONE();
}
